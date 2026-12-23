#include "modernime/fcitx5/wayland_candidate_bridge.h"
#include "modernime/fcitx5/fcitx_engine.h"
#include "modernime/ui/wayland_candidate_frame.h"
#include "modernime/ui/candidate_theme_resolver.h"

#include <dbus_public.h>
#include <fcitx/addonmanager.h>
#include <fcitx/instance.h>
#include <fcitx/event.h>
#include <fcitx/userinterfacemanager.h>
#include <fcitx-utils/dbus/bus.h>
#include <fcitx-utils/event.h>
#include <fcitx-utils/dbus/servicewatcher.h>

#include <cmath>
#include <cstdlib>
#include <string_view>

namespace modernime::fcitx5 {
namespace {
constexpr auto kService = "org.modernime.Panel";
constexpr auto kPath = "/org/kde/impanel";
constexpr auto kInterface = "org.modernime.Panel1";
}

struct WaylandCandidateBridge::Impl {
    explicit Impl(fcitx::Instance &fcitxInstance) : instance(fcitxInstance) {
        const auto *session = std::getenv("XDG_SESSION_TYPE");
        if (!session || std::string_view(session) != "wayland") return;
        auto *addon = instance.addonManager().addon("dbus", true);
        if (!addon) return;
        bus = addon->call<fcitx::IDBusModule::bus>();
        if (!bus) return;
        themeResolver.emplace();
        constexpr std::uint64_t themePollUs = 1500000;
        themeTimer = instance.eventLoop().addTimeEvent(
            CLOCK_MONOTONIC, fcitx::now(CLOCK_MONOTONIC) + themePollUs, themePollUs,
            [this](fcitx::EventSourceTime *source, std::uint64_t) {
                // Fcitx does not run a GLib main loop in every Wayland
                // configuration. Poll the cached GSettings backend here,
                // away from input events. The next natural frame uses it.
                themeResolver->refreshSystemTheme();
                source->setNextInterval(themePollUs);
                source->setEnabled(true);
                return true;
            });
        watcher = std::make_unique<fcitx::dbus::ServiceWatcher>(*bus);
        const auto ownerChanged = [this](const std::string &name, const std::string &,
                                         const std::string &owner) {
            if (name == kService) panelOwner = owner;
            else kimpanelOwner = owner;
            viewportScale = viewportWidth = 0;
            invalidate();
        };
        panelWatch = watcher->watchService(kService, ownerChanged);
        kimpanelWatch = watcher->watchService("org.kde.impanel", ownerChanged);
        selection = bus->addMatch(fcitx::dbus::MatchRule(kService, kPath, kInterface,
            "SelectFrame"), [this](fcitx::dbus::Message &message) {
                std::string token;
                double x = 0.0, y = 0.0;
                message >> token >> x >> y;
                auto *context = displayedContext.get();
                auto list = displayedList.lock();
                if (!validSender(message) || !context || !eligible(*context) ||
                    !list || list != context->inputPanel().candidateList() ||
                    token != std::to_string(serial) || !std::isfinite(x) || !std::isfinite(y)) {
                    return true;
                }
                const int index = ui::hitTestCandidate(frame.layout, frame.metrics, x, y);
                if (index >= 0 && index < list->size()) {
                    list->candidate(index).select(context);
                }
                return true;
            });
        focusOut = instance.watchEvent(fcitx::EventType::InputContextFocusOut,
            fcitx::EventWatcherPhase::Default, [this](fcitx::Event &event) {
                if (static_cast<fcitx::InputContextEvent &>(event).inputContext() == displayedContext.get()) {
                    clearDisplayedFrame();
                }
            });
        viewport = bus->addMatch(fcitx::dbus::MatchRule(kService, kPath, kInterface,
            "ViewportChanged"), [this](fcitx::dbus::Message &message) {
                double width = 0.0, scale = 0.0;
                message >> width >> scale;
                if (!validSender(message) || !std::isfinite(width) || !std::isfinite(scale) ||
                    width < 1 || scale < 1 || scale > 4 || (width == viewportWidth && scale == viewportScale)) {
                    return true;
                }
                viewportWidth = width;
                viewportScale = scale;
                if (auto *context = displayedContext.get(); context && eligible(*context)) {
                    publish(*context, settings);
                    context->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel, true);
                }
                return true;
            });
    }

    bool connected() const {
        return bus && !panelOwner.empty() && panelOwner == kimpanelOwner &&
               instance.userInterfaceManager().currentUI() == "kimpanel";
    }

    bool validSender(const fcitx::dbus::Message &message) const {
        return connected() && message.sender() == panelOwner;
    }

    bool eligible(fcitx::InputContext &context) const {
        return connected() && context.hasFocus() &&
               instance.lastFocusedInputContext() == &context &&
               instance.inputMethod(&context) == "modernime" &&
               !context.capabilityFlags().testAny(fcitx::CapabilityFlag::PasswordOrSensitive);
    }

    void invalidate() {
        displayedContext = {};
        displayedList.reset();
        frame = {};
        ++serial;
    }

    void clearDisplayedFrame() {
        if (connected()) {
            auto msg = bus->createMethodCall(panelOwner.c_str(), kPath, kInterface, "ClearFrame");
            msg.send();
        }
        invalidate();
    }

    void publish(fcitx::InputContext &context, const core::ModernIMESettings &appearance) {
        if (!connected()) return;
        // An empty publication from a different context cannot hide the active
        // context's frame. Fcitx sends the ordinary hide signals on focus out.
        if (!eligible(context)) {
            if (displayedContext.get() == &context) clearDisplayedFrame();
            return;
        }
        auto list = std::dynamic_pointer_cast<FcitxCandidateList>(context.inputPanel().candidateList());
        if (!list || list->totalSize() == 0) {
            clearDisplayedFrame();
            return;
        }
        invalidate();
        settings = appearance;
        const auto mode = list->layoutHint() == fcitx::CandidateLayoutHint::Vertical
            ? core::CandidatePageMode::Clipboard : core::CandidatePageMode::Pinyin;
        const auto output = [&](const fcitx::Text &text) {
            return instance.outputFilter(&context, text).toString();
        };
        frame = ui::paintWaylandCandidatePage(static_cast<std::size_t>(list->totalSize()),
            static_cast<std::size_t>(std::max(0, list->globalCursorIndex())), mode, settings,
            viewportScale > 0 ? viewportScale : std::max(1.0, context.scaleFactor()),
            viewportWidth, [&](std::size_t index) {
                const auto &candidate = list->candidateFromAll(static_cast<int>(index));
                core::CandidateItem item;
                item.text = output(candidate.text());
                if (const auto *word = dynamic_cast<const FcitxCandidateWord *>(&candidate)) {
                    item.annotation = output(fcitx::Text(word->annotation()));
                    item.readingHint = word->readingHint();
                    item.readingHintAfterCharIndex = word->readingHintAfterCharIndex();
                }
                return item;
            }, themeResolver ? themeResolver->resolve(settings) : settings.candidateTheme);
        if (frame.png.empty()) return;
        list->setPageBoundaries(frame.boundaries);
        if (frame.layout.candidates.size() != static_cast<std::size_t>(list->size())) return;
        std::vector<std::string> texts;
        for (int i = 0; i < list->size(); ++i) {
            // ModernIME words keep annotations in their own fields.
            // The plain candidate text is also the legacy Kimpanel text.
            texts.push_back(output(list->candidate(i).text()));
        }
        // Use the same connection as Fcitx Kimpanel. SetFrame arrives before
        // SetLookupTable and the latter confirms the displayed page atomically.
        auto msg = bus->createMethodCall(panelOwner.c_str(), kPath, kInterface, "SetFrame");
        msg << std::to_string(serial) << frame.width << frame.height << frame.png
            << texts << static_cast<std::int32_t>(list->cursorIndex());
        if (msg.send()) {
            displayedContext = context.watch();
            displayedList = list;
        }
    }

    fcitx::Instance &instance;
    fcitx::dbus::Bus *bus = nullptr;
    std::unique_ptr<fcitx::dbus::ServiceWatcher> watcher;
    std::unique_ptr<fcitx::dbus::ServiceWatcherEntry> panelWatch, kimpanelWatch;
    std::unique_ptr<fcitx::dbus::Slot> selection, viewport;
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::EventHandler>> focusOut;
    std::string panelOwner, kimpanelOwner;
    double viewportWidth = 0.0, viewportScale = 0.0;
    std::uint64_t serial = 0;
    fcitx::TrackableObjectReference<fcitx::InputContext> displayedContext;
    std::weak_ptr<fcitx::CandidateList> displayedList;
    ui::WaylandCandidateFrame frame;
    core::ModernIMESettings settings;
    std::optional<ui::CandidateThemeResolver> themeResolver;
    std::unique_ptr<fcitx::EventSourceTime> themeTimer;
};

WaylandCandidateBridge::WaylandCandidateBridge(fcitx::Instance &instance)
    : impl_(std::make_unique<Impl>(instance)) {}
WaylandCandidateBridge::~WaylandCandidateBridge() = default;
bool WaylandCandidateBridge::connected() const { return impl_->connected(); }
void WaylandCandidateBridge::publish(fcitx::InputContext &context,
                                     const core::ModernIMESettings &settings) {
    impl_->publish(context, settings);
}

} // namespace modernime::fcitx5
