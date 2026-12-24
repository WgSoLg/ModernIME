#include "modernime/fcitx5/fcitx_engine.h"
#include <fcitx/addonmanager.h>
#include <fcitx/inputcontextmanager.h>
#include <fcitx/instance.h>
#include <fcitx-utils/utf8.h>
#include <getopt.h>
#include <cstdlib>
#include <iostream>

using namespace modernime;

namespace {
void check(bool condition, const char *message) {
    if (!condition) { std::cerr << "typing features: " << message << '\n'; std::exit(1); }
}
std::size_t byteAt(const std::string &text, std::size_t chars) {
    std::size_t i = 0;
    while (i < text.size() && chars--) {
        ++i;
        while (i < text.size() && (static_cast<unsigned char>(text[i]) & 0xc0) == 0x80) ++i;
    }
    return i;
}
#ifdef MODERNIME_TEST_CURSOR_API
using DocumentContext = fcitx::InputContextV2;
#else
using DocumentContext = fcitx::InputContext;
#endif
class Document final : public DocumentContext {
public:
    Document(fcitx::InputContextManager &manager, const std::string &program = "typing-test")
        : DocumentContext(manager, program) {
        created();
        setCapabilityFlags(fcitx::CapabilityFlag::SurroundingText);
#ifdef MODERNIME_TEST_CURSOR_API
        setCapabilityFlags(capabilityFlags() | fcitx::CapabilityFlag::CommitStringWithCursor);
#endif
        focusIn();
        sync();
    }
    ~Document() override { destroy(); }
    const char *frontend() const override { return "typing-test"; }
    std::string text;
    std::size_t cursor = 0;
    void sync() {
        if (capabilityFlags().test(fcitx::CapabilityFlag::SurroundingText)) {
            surroundingText().setText(text, static_cast<unsigned>(cursor), static_cast<unsigned>(cursor));
        }
    }
protected:
    void commitStringImpl(const std::string &s) override {
        text.insert(byteAt(text, cursor), s); cursor += fcitx::utf8::length(s); sync();
    }
#ifdef MODERNIME_TEST_CURSOR_API
    void commitStringWithCursorImpl(const std::string &s, std::size_t pos) override {
        text.insert(byteAt(text, cursor), s); cursor += pos; sync();
    }
#endif
    void deleteSurroundingTextImpl(int offset, unsigned size) override {
        auto start = static_cast<std::size_t>(static_cast<int>(cursor) + offset);
        text.erase(byteAt(text, start), byteAt(text, start + size) - byteAt(text, start));
        cursor = start; sync();
    }
    void forwardKeyImpl(const fcitx::ForwardKeyEvent &event) override {
        if (!event.isRelease()) {
            const auto total = fcitx::utf8::length(text);
            if (event.key().sym() == FcitxKey_Left && cursor) {
                --cursor;
            } else if (event.key().sym() == FcitxKey_Right && cursor < total) {
                ++cursor;
            } else if (event.key().sym() == FcitxKey_Delete && cursor < total) {
                text.erase(byteAt(text, cursor), byteAt(text, cursor + 1) - byteAt(text, cursor));
            } else if (event.key().sym() == FcitxKey_BackSpace && cursor) {
                text.erase(byteAt(text, cursor - 1), byteAt(text, cursor) - byteAt(text, cursor - 1));
                --cursor;
            }
        }
        sync();
    }
    void updatePreeditImpl() override {}
};

void testPairs(fcitx::Instance &instance) {
    Document doc(instance.inputContextManager());
    fcitx5::FcitxEngineHost host(doc);
    fcitx5::ModernIMEController controller(host);
    host.setController(controller);
    auto punctuation = [&](char c) {
        controller.setContext(doc.text.substr(0, byteAt(doc.text, doc.cursor)),
                              doc.text.substr(byteAt(doc.text, doc.cursor)));
        return controller.handle({fcitx5::KeyKind::Punctuation, c});
    };
    check(punctuation('('), "opening parenthesis handled");
    check(doc.text == "（）" && doc.cursor == 1, "pair inserted with cursor inside");
    check(punctuation('"'), "nested quotes handled");
    check(doc.text == "（“”）" && doc.cursor == 2, "nested pair");
    controller.handle({fcitx5::KeyKind::Backspace});
    check(doc.text == "（）" && doc.cursor == 1, "backspace removes empty quote pair");
    check(punctuation(')'), "closing owned parenthesis handled");
    check(doc.text == "（）" && doc.cursor == 2, "closing key skips generated closer");
    controller.reset();
    doc.text.clear(); doc.cursor = 0; doc.sync();
    check(punctuation('\''), "single quote handled outside pinyin");
    check(doc.text == "‘’" && doc.cursor == 1, "single quotes pair");
    controller.reset(); doc.text.clear(); doc.cursor = 0; doc.sync();
    doc.setCapabilityFlags(fcitx::CapabilityFlag::SurroundingText);
    check(punctuation('(') && doc.text == "（）" && doc.cursor == 1, "legacy client uses ordered cursor key fallback");
    doc.commitString("abc");
    check(punctuation(')') && doc.text == "（abc）" && doc.cursor == 5, "closer skips after ASCII content inside pair");
    controller.reset(); doc.text.clear(); doc.cursor = 0; doc.sync();
    check(punctuation('('), "new pair inserted");
    controller.reset();
    check(!controller.handle({fcitx5::KeyKind::Backspace}) && doc.text == "（）", "focus reset drops ownership of previous pair");
    doc.text = "选中"; doc.cursor = 0; doc.sync(); doc.surroundingText().setCursor(0, 2);
    check(!host.insertPair("（", "）") && doc.text == "选中", "selected text refuses automatic pair editing");
    doc.text.clear(); doc.cursor = 0; doc.sync();
    controller.setSensitive(true);
    check(punctuation('(') && doc.text == "（", "sensitive input retains ordinary punctuation without pair");
}

// A focused application's own editor actions (e.g. clear and load a template)
// can publish the original text again without any intervening keyboard event.
void testPairOwnershipAfterReportedExternalEdit(fcitx::Instance &instance) {
    using namespace fcitx5;
    ModernIMEInputMethod engine(&instance.addonManager());
    const auto entries = engine.listInputMethods();
    for (const auto key : {FcitxKey_parenright, FcitxKey_BackSpace, FcitxKey_Delete}) {
        Document doc(instance.inputContextManager(), "typing-external-edit");
        fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
        engine.activate(entries.front(), in);
        auto *state = engine.state(&doc);
        const auto send = [&](fcitx::KeySym symbol) {
            fcitx::KeyEvent event(&doc, fcitx::Key(symbol));
            engine.keyEvent(entries.front(), event);
            return event.accepted();
        };
        const auto report = [&](std::string text, std::size_t cursor) {
            doc.text = std::move(text); doc.cursor = cursor; doc.sync();
            state->syncSurroundingContext(true);
        };
        report("前后", 1);
        check(send(FcitxKey_parenleft) && doc.text == "前（）后",
              "external-edit fixture opens pair between existing text");
        // Qt first reports the committed text after the closer, before the
        // forwarded Left moves the real cursor inside. Both are valid.
        report("前（）后", 3);
        report("前（）后", 2);
        report("", 0); // editor reports a genuinely empty surrounding text
        report("前（）后", 2); // editor reloads a new, unrelated identical pair
        if (key == FcitxKey_parenright) {
            check(send(key) && doc.text == "前（））后" && doc.cursor == 3,
                  "reported external replacement must not skip foreign closer");
        } else {
            check(!send(key), "reported external replacement must not delete foreign pair");
            doc.forwardKey(fcitx::Key(key));
            check(doc.text == (key == FcitxKey_BackSpace ? "前）后" : "前（后"),
                  "ordinary application deletion removes one character only");
        }
    }
}

void testPairSurvivesUnseenDocumentRegion(fcitx::Instance &instance) {
    using namespace fcitx5;
    ModernIMEInputMethod engine(&instance.addonManager());
    const auto entries = engine.listInputMethods();
    Document doc(instance.inputContextManager(), "typing-pair-window");
    fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
    engine.activate(entries.front(), in);
    auto *state = engine.state(&doc);
    const auto send = [&](fcitx::KeySym symbol) {
        fcitx::KeyEvent event(&doc, fcitx::Key(symbol));
        engine.keyEvent(entries.front(), event);
        return event.accepted();
    };
    const auto report = [&](std::string text, std::size_t cursor) {
        doc.text = std::move(text); doc.cursor = cursor; doc.sync();
        state->syncSurroundingContext(true);
    };
    report("前\n后", 2);
    check(send(FcitxKey_parenleft) && doc.text == "前\n（）后",
          "pair after a line boundary is inserted normally");
    report("前\n（）后", 3);
    report("前\n（）后", 1); // mouse moves to a different line; suffix is not visible
    report("前\n（）后", 3);
    check(send(FcitxKey_parenright) && doc.text == "前\n（）后" && doc.cursor == 4,
          "clipped previous line cannot prove an owned pair disappeared");
    report("前后", 1);
    check(send(FcitxKey_parenleft), "pair before control-filtering fixture");
    report("前（）后", 2);
    report("前（\x01）后", 3); // filtered control makes projected offsets ambiguous
    report("前（）后", 2);
    check(send(FcitxKey_parenright) && doc.text == "前（）后" && doc.cursor == 3,
          "filtered control cannot invent contradictory ownership evidence");
}

// Fcitx cursor offsets are local to the host-reported surrounding text.
// A frontend may change that window without changing the actual document.
void testPairSurvivesHostWindowShift(fcitx::Instance &instance) {
    using namespace fcitx5;
    ModernIMEInputMethod engine(&instance.addonManager());
    const auto entries = engine.listInputMethods();
    for (const auto key : {FcitxKey_parenright, FcitxKey_BackSpace, FcitxKey_Delete}) {
        Document doc(instance.inputContextManager(), "typing-window-shift");
        fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
        engine.activate(entries.front(), in);
        auto *state = engine.state(&doc);
        const auto send = [&](fcitx::KeySym symbol) {
            fcitx::KeyEvent event(&doc, fcitx::Key(symbol));
            engine.keyEvent(entries.front(), event);
            return event.accepted();
        };
        const auto reportWindow = [&](std::string text, std::size_t cursor) {
            doc.text = std::move(text); doc.cursor = cursor; doc.sync();
            state->syncSurroundingContext(true);
        };
        reportWindow("甲前后乙", 2);
        check(send(FcitxKey_parenleft) && doc.text == "甲前（）后乙",
              "window-shift fixture owns a pair in surrounding text");
        reportWindow("甲前（）后乙", 3);
        // Only the host's local projection changes, not the actual pair.
        reportWindow("（）后乙", 1);
        reportWindow("后乙", 1);
        // A different local region may have exactly the same external anchors
        // but no pair. Its nonempty report is indistinguishable from deletion.
        reportWindow("甲前后乙", 2);
        reportWindow("甲前（）后乙", 3);
        check(send(key), "unseen pair after local window shift retains ownership");
        if (key == FcitxKey_parenright) {
            check(doc.text == "甲前（）后乙" && doc.cursor == 4,
                  "closing an owned pair after local window shift must skip exactly once");
        } else {
            check(doc.text == "甲前后乙" && doc.cursor == 2,
                  "empty owned pair after local window shift must delete exactly once");
        }
    }
}

void testNestedPairNotificationOwnership(fcitx::Instance &instance) {
    using namespace fcitx5;
    ModernIMEInputMethod engine(&instance.addonManager());
    const auto entries = engine.listInputMethods();
    Document doc(instance.inputContextManager(), "typing-nested-notification");
    fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
    engine.activate(entries.front(), in);
    auto *state = engine.state(&doc);
    const auto send = [&](fcitx::KeySym symbol) {
        fcitx::KeyEvent event(&doc, fcitx::Key(symbol));
        engine.keyEvent(entries.front(), event);
        return event.accepted();
    };
    const auto report = [&](std::string text, std::size_t cursor) {
        doc.text = std::move(text); doc.cursor = cursor; doc.sync();
        state->syncSurroundingContext(true);
    };
    report("前后", 1);
    check(send(FcitxKey_parenleft) && doc.text == "前（）后",
          "nested notification fixture opens outer pair");
    report("前（）后", 3); // legacy client first reports cursor after commit
    report("前（）后", 2);
    check(send(FcitxKey_bracketleft) && doc.text == "前（【】）后",
          "nested notification fixture opens inner pair");
    report("前（【】）后", 4);
    report("前（【】）后", 3);
    check(send(FcitxKey_BackSpace) && doc.text == "前（）后" && doc.cursor == 2,
          "confirmed empty inner pair deletes exactly once");
    report("前（）后", 2);
    check(send(FcitxKey_parenright) && doc.text == "前（）后" && doc.cursor == 3,
          "observed inner deletion must retain outer ownership");
}

void testContextCacheHostEdits(fcitx::Instance &instance) {
    Document doc(instance.inputContextManager());
    fcitx5::FcitxEngineHost host(doc);
    fcitx5::ModernIMEController controller(host);
    fcitx5::SurroundingContextCache cache;
    host.setController(controller, &cache);
    cache.observe(doc.surroundingText());
    host.commit("你好");
    auto window = cache.current(doc.surroundingText());
    check(window.first == "你好" && window.second.empty(),
          "host commits invalidate the previous context projection");
    cache.observe(doc.surroundingText());
    check(host.insertPair("（", "）"), "context fixture inserts a real pair");
    window = cache.current(doc.surroundingText());
    check(window.first == "你好（" && window.second == "）",
          "pair insertion invalidates text and cursor projection");
    cache.observe(doc.surroundingText());
    check(host.replaceSurrounding("（", "）", ""), "context fixture removes its own pair");
    window = cache.current(doc.surroundingText());
    check(window.first == "你好" && window.second.empty(),
          "surrounding replacement invalidates the previous context projection");
}

void testSharedPairContextProjection(fcitx::Instance &instance) {
    using namespace fcitx5;
    Document doc(instance.inputContextManager());
    FcitxEngineHost host(doc);
    ModernIMEController controller(host);
    SurroundingContextCache cache;
    host.setController(controller, &cache);
    const auto compare = [&](std::string before, std::string after,
                             bool rightEdgeVisible, bool contiguous) {
        doc.text = before + after;
        doc.cursor = fcitx::utf8::length(before);
        doc.sync();
        cache.observe(doc.surroundingText());
        const auto expectedContext = cache.current(doc.surroundingText());
        const auto expectedEdit = host.textEditContext();
        std::optional<PairDocumentObservation> sharedEdit;
        cache.observe(doc.surroundingText(), &sharedEdit);
        const auto sharedContext = cache.current(doc.surroundingText());
        check(sharedContext.first == expectedContext.first &&
              sharedContext.second == expectedContext.second &&
              sharedContext.availability == expectedContext.availability,
              "shared notification preserves exact 32-character language projection");
        check(sharedEdit && expectedEdit && sharedEdit->context == *expectedEdit,
              "shared notification preserves exact authorized 256-character edit projection");
        check(sharedEdit->rightEdgeVisible == rightEdgeVisible &&
              sharedEdit->contiguous == contiguous,
              "ownership evidence distinguishes true right edge and filtered controls");
        return std::pair{sharedContext, sharedEdit->context};
    };
    compare("", "", true, true);
    compare("前（", "）后", true, true);
    const auto [language, edit] = compare(std::string(300, 'a') + "甲乙\x01\t丙",
        "丁\x02\t戊" + std::string(300, 'b'), false, false);
    check(language.first == std::string(27, 'a') + "甲乙\t丙" &&
          language.second == "丁\t戊" + std::string(28, 'b') &&
          edit.before == std::string(251, 'a') + "甲乙\t丙" &&
          edit.after == "丁\t戊" + std::string(252, 'b'),
          "32/256 limits count raw UTF-8 codepoints before filtering");
    compare(std::string(300, 'a') + "前\n甲\x01乙", "后\r下一行" + std::string(300, 'b'),
            false, false);
    const auto [line, lineEdit] = compare("前\n", "\n后", false, true);
    check(line.availability == ContextAvailability::Invalidated &&
          lineEdit.before.empty() && lineEdit.after.empty(),
          "language empty line invalidation differs from valid editing boundary");
    compare(std::string(500000, 'a') + "甲（", "）乙" + std::string(300, 'b'), false, true);

    std::optional<PairDocumentObservation> selectedEdit = PairDocumentObservation{};
    doc.surroundingText().setCursor(0, 2);
    cache.observe(doc.surroundingText(), &selectedEdit);
    check(!selectedEdit && !host.textEditContext(), "selection rejects edit projection");
    doc.sync();
    doc.focusOut();
    check(!host.textEditContext(), "unfocused input cannot expose edit projection");
    doc.focusIn();
    doc.setCapabilityFlags(doc.capabilityFlags() |
                           fcitx::CapabilityFlag::Password);
    check(!host.textEditContext(), "Password-only input cannot expose edit projection");
    doc.setCapabilityFlags(fcitx::CapabilityFlag::SurroundingText);
    doc.setCapabilityFlags(doc.capabilityFlags() | fcitx::CapabilityFlag::Sensitive);
    check(!host.textEditContext(), "Sensitive-only input cannot expose edit projection");
    doc.setCapabilityFlags(fcitx::CapabilityFlag::SurroundingText);
    doc.surroundingText().invalidate();
    selectedEdit = PairDocumentObservation{};
    cache.observe(doc.surroundingText(), &selectedEdit);
    check(!selectedEdit && !host.textEditContext(), "invalid surrounding text cannot expose edit projection");
}

void testSmartPunctuation(fcitx::Instance &instance) {
    Document doc(instance.inputContextManager());
    fcitx5::FcitxEngineHost host(doc);
    fcitx5::ModernIMEController controller(host);
    host.setController(controller);
    for (const auto &token : {"snake_", "https://", "file.name/", "name@"}) {
        doc.text = token; doc.cursor = fcitx::utf8::length(doc.text); doc.sync();
        controller.setContext(doc.text, "");
        check(!controller.handle({fcitx5::KeyKind::Punctuation, '_'}),
              "identifier punctuation retains ASCII underscore");
    }
    doc.text.clear(); doc.cursor = 0; doc.sync(); controller.setContext("", "");
    check(controller.handle({fcitx5::KeyKind::Punctuation, '_'}), "standalone underscore handled");
    check(doc.text == "——", "standalone underscore remains Chinese dash");
    fcitx5::ControllerOptions options;
    options.punctuationOverrides = {{'_', "_"}};
    controller.setOptions(options);
    doc.text.clear(); doc.cursor = 0; doc.sync(); controller.setContext("", "");
    check(controller.handle({fcitx5::KeyKind::Punctuation, '_'}) && doc.text == "_", "custom mapping overrides standalone punctuation");
    // Chinese context + digit + '.' / ':' keeps half-width decimal/time separator while preserving ',' full-width
    doc.text = "我买了3"; doc.cursor = fcitx::utf8::length(doc.text); doc.sync();
    controller.setContext(doc.text, "");
    check(!controller.handle({fcitx5::KeyKind::Punctuation, '.'}), "Chinese+digit+dot keeps half-width dot");
    doc.text = "下午3"; doc.cursor = fcitx::utf8::length(doc.text); doc.sync();
    controller.setContext(doc.text, "");
    check(!controller.handle({fcitx5::KeyKind::Punctuation, ':'}), "Chinese+digit+colon keeps half-width colon");
    doc.text = "第3"; doc.cursor = fcitx::utf8::length(doc.text); doc.sync();
    controller.setContext("第3", "章");
    check(controller.handle({fcitx5::KeyKind::Punctuation, ','}) && doc.text == "第3，",
          "Chinese+digit before Chinese context keeps full-width comma");
    options.punctuationEnabled = false; controller.setOptions(options);
    check(!controller.handle({fcitx5::KeyKind::Punctuation, '_'}), "punctuation master switch disables override");
}

void testApplicationModes(fcitx::Instance &instance) {
    auto settings = core::defaultSettings();
    settings.appInputModes["code"] = core::InputMode::English;
    settings.rememberModePerApp = true;
    settings.learningEnabled = false;
    const auto path = core::SettingsPaths::fromEnvironment(std::getenv("XDG_CONFIG_HOME"),
        std::getenv("XDG_DATA_HOME"), "").settingsFile;
    check(core::SettingsStore::save(path, settings), "save app rules");
    fcitx5::ModernIMEInputMethod engine(&instance.addonManager());
    const auto entries = engine.listInputMethods();
    const auto &entry = entries.front();
    Document code(instance.inputContextManager(), "code");
    fcitx::InputContextEvent in(&code, fcitx::EventType::InputContextFocusIn);
    engine.activate(entry, in);
    check(!engine.state(&code)->controller().active(), "per-app English default");
    fcitx::KeyEvent toggle(&code, fcitx::Key(FcitxKey_space,
        fcitx::KeyStates({fcitx::KeyState::Ctrl, fcitx::KeyState::Shift})));
    engine.keyEvent(entry, toggle);
    check(toggle.accepted() && engine.state(&code)->controller().active(), "manual app mode switch");
    fcitx::InputContextEvent out(&code, fcitx::EventType::InputContextFocusOut);
    engine.deactivate(entry, out);
    engine.activate(entry, in);
    check(engine.state(&code)->controller().active(), "app remembers manual mode across focus");
    Document other(instance.inputContextManager(), "chat");
    fcitx::InputContextEvent otherIn(&other, fcitx::EventType::InputContextFocusIn);
    engine.activate(entry, otherIn);
    check(engine.state(&other)->controller().active(), "other app uses global Chinese default");
}

void testUndo(fcitx::Instance &instance) {
    fcitx5::ModernIMEInputMethod engine(&instance.addonManager());
    const auto entries = engine.listInputMethods();
    const auto &entry = entries.front();
    Document doc(instance.inputContextManager());
    fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
    engine.activate(entry, in);
    auto send = [&](fcitx::Key key, bool release = false) {
        fcitx::KeyEvent event(&doc, key, release); engine.keyEvent(entry, event); return event.accepted();
    };
    for (const char c : std::string("nihao")) check(send(fcitx::Key(std::string(1, c))), "pinyin accepted");
    check(send(fcitx::Key(FcitxKey_space)) && doc.text == "你好", "candidate commits to document");
    const auto undo = fcitx::Key(FcitxKey_BackSpace,
        fcitx::KeyStates({fcitx::KeyState::Ctrl, fcitx::KeyState::Shift}));
    send(fcitx::Key(FcitxKey_Control_L));
    send(fcitx::Key(FcitxKey_Shift_L, fcitx::KeyState::Ctrl));
    check(send(undo), "physical Ctrl then Shift preserves the undo shortcut");
    send(fcitx::Key(FcitxKey_Shift_L, fcitx::KeyState::Ctrl), true);
    send(fcitx::Key(FcitxKey_Control_L), true);
    check(doc.text.empty() && engine.state(&doc)->controller().page().rawInput == "nihao",
          "undo restores original keystrokes and candidates");
    check(!send(undo), "repeated undo cannot delete again");
    check(!send(fcitx::Key(FcitxKey_BackSpace, fcitx::KeyState::Ctrl)), "Ctrl+BackSpace remains application word deletion");
    send(fcitx::Key(FcitxKey_Escape));
    for (const char c : std::string("nihaoma")) send(fcitx::Key(std::string(1, c)));
    auto &controller = engine.state(&doc)->controller();
    bool selected = false;
    for (std::size_t i = 0; i < controller.page().items.size(); ++i) {
        if (controller.page().items[i].text == "你好") { selected = controller.select(i); break; }
    }
    check(selected && doc.text == "你好" && controller.page().rawInput == "ma", "partial selection keeps suffix");
    check(send(undo) && doc.text.empty() && controller.page().rawInput == "nihaoma",
          "partial undo restores consumed prefix plus original suffix");
    send(fcitx::Key(FcitxKey_space));
    doc.cursor = 0; doc.sync();
    check(!send(undo) && !doc.text.empty(), "moved cursor cannot undo another position");
    doc.text.clear(); doc.cursor = 0; doc.sync(); controller.reset();
    for (const char c : std::string("nihao")) send(fcitx::Key(std::string(1, c)));
    send(fcitx::Key(FcitxKey_space));
    doc.commitString("!");
    check(!send(undo) && doc.text == "你好!", "external text insertion cancels undo");
    doc.text.clear(); doc.cursor = 0; doc.sync(); controller.reset();
    for (const char c : std::string("nihao")) send(fcitx::Key(std::string(1, c)));
    send(fcitx::Key(FcitxKey_space));
    doc.surroundingText().setCursor(2, 0);
    check(!send(undo) && doc.text == "你好", "selection cancels undo without deleting text");
    doc.text.clear(); doc.cursor = 0; doc.sync(); controller.reset();
    send(fcitx::Key(FcitxKey_parenleft));
    for (const char c : std::string("nihao")) send(fcitx::Key(std::string(1, c)));
    send(fcitx::Key(FcitxKey_parenright));
    check(doc.text == "（你好）" && doc.cursor == 4, "closing pair commits pending Chinese without duplicating closer");
    // Pending Chinese candidate after ASCII token still auto-pairs '('
    controller.reset(); doc.text = "Python"; doc.cursor = 6; doc.sync();
    for (const char c : std::string("nihao")) send(fcitx::Key(std::string(1, c)));
    send(fcitx::Key(FcitxKey_parenleft));
    check(doc.text == "Python你好（）" && doc.cursor == 9,
          "pending Chinese candidate after ASCII token auto-pairs parenthesis");
}

void testTemporaryEnglish(fcitx::Instance &instance) {
    fcitx5::ModernIMEInputMethod engine(&instance.addonManager());
    const auto entries = engine.listInputMethods();
    Document doc(instance.inputContextManager());
    fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
    engine.activate(entries.front(), in);
    auto send = [&](fcitx::Key key) {
        fcitx::KeyEvent event(&doc, key); engine.keyEvent(entries.front(), event); return event.accepted();
    };
    const auto trigger = fcitx::Key(FcitxKey_E,
        fcitx::KeyStates({fcitx::KeyState::Ctrl, fcitx::KeyState::Shift}));
    check(send(trigger), "temporary English shortcut starts an idle fragment");
    for (const char c : std::string("User_42@example.com"))
        check(send(fcitx::Key(std::string(1,c))), "temporary English retains literal ASCII");
    check(send(fcitx::Key(FcitxKey_Return)) && doc.text == "User_42@example.com", "literal fragment commits");
    check(send(fcitx::Key(FcitxKey_n)) && engine.state(&doc)->controller().page().rawInput == "n", "Chinese resumes after temporary English");
    check(!send(trigger) && engine.state(&doc)->controller().page().rawInput == "n", "existing Chinese composition is preserved");
    send(fcitx::Key(FcitxKey_Escape));
    send(trigger); send(fcitx::Key(FcitxKey_a)); send(fcitx::Key(FcitxKey_Escape));
    check(doc.text == "User_42@example.com", "escape discards temporary fragment");
    send(trigger); send(fcitx::Key(FcitxKey_x)); send(fcitx::Key(FcitxKey_space));
    check(doc.text == "User_42@example.comx ", "space commits with literal separator");
    send(trigger); send(fcitx::Key(FcitxKey_v)); send(fcitx::Key(FcitxKey_2));
    send(fcitx::Key(FcitxKey_Return));
    check(doc.text.ends_with("v2"), "temporary English bypasses clipboard trigger");
    send(trigger); send(fcitx::Key(FcitxKey_a)); send(fcitx::Key(FcitxKey_b));
    send(fcitx::Key(FcitxKey_Left)); send(fcitx::Key(FcitxKey_X)); send(fcitx::Key(FcitxKey_Delete));
    send(fcitx::Key(FcitxKey_Return));
    check(doc.text.ends_with("aX"), "temporary fragment supports cursor insertion and forward deletion");
    for (const std::string &frag : {std::string("utf-8"), std::string("a=1"), std::string("c++"), std::string("foo`bar")}) {
        send(trigger);
        for (const char c : frag) {
            if (!send(fcitx::Key(std::string(1, c)))) doc.commitString(std::string(1, c));
        }
        send(fcitx::Key(FcitxKey_Return));
        check(doc.text.ends_with(frag),
              "temporary English preserves '-', '=', '+' and backtick instead of page-nav or filter");
    }
    // Short Shift tap during temporary English commits buffer instead of discarding via Escape
    send(trigger);
    for (const char c : std::string("ok")) send(fcitx::Key(std::string(1, c)));
    send(fcitx::Key(FcitxKey_Shift_L));
    {
        fcitx::KeyEvent releaseEv(&doc, fcitx::Key(FcitxKey_Shift_L), true);
        engine.keyEvent(entries.front(), releaseEv);
    }
    check(doc.text.ends_with("ok") && !engine.state(&doc)->controller().auxiliaryInputActive(),
          "short Shift tap in temporary English commits fragment and toggles English");
}

void testTemporaryEnglishApplicationShortcuts(fcitx::Instance &instance) {
    fcitx5::ModernIMEInputMethod engine(&instance.addonManager());
    const auto entries = engine.listInputMethods();
    for (const auto symbol : {FcitxKey_c, FcitxKey_Delete}) {
        Document doc(instance.inputContextManager());
        fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
        engine.activate(entries.front(), in);
        auto send = [&](fcitx::Key key) {
            fcitx::KeyEvent event(&doc, key);
            engine.keyEvent(entries.front(), event);
            return event.accepted();
        };
        check(send(fcitx::Key(FcitxKey_E,
                  fcitx::KeyStates({fcitx::KeyState::Ctrl, fcitx::KeyState::Shift}))),
              "temporary English opens for application shortcut");
        for (const char c : std::string("abc"))
            check(send(fcitx::Key(std::string(1, c))), "shortcut fragment accepted");
        auto &controller = engine.state(&doc)->controller();
        check(!send(fcitx::Key(FcitxKey_Control_L)) && controller.temporaryEnglishMode() && doc.text.empty(),
              "physical modifier preserves the pending fragment");
        check(!send(fcitx::Key(symbol, fcitx::KeyState::Ctrl)), "application shortcut passes through");
        check(doc.text == "abc" && !controller.temporaryEnglishMode(),
              "both unmapped Ctrl+C and mapped Ctrl+Delete commit before passing through");
        fcitx::InputContextEvent out(&doc, fcitx::EventType::InputContextFocusOut);
        engine.deactivate(entries.front(), out);
        check(doc.text == "abc", "application shortcut fragment survives later focus out");
    }
}

void testAuxiliaryArrowNavigation(fcitx::Instance &instance) {
    fcitx5::ModernIMEInputMethod engine(&instance.addonManager());
    const auto entries = engine.listInputMethods();
    struct Query {
        const char *input;
        const char *first;
        const char *second;
    };
    for (const auto &query : {Query{"u+yiyi", "丂", "丈"}, Query{"v;jiantou", "→", "←"}}) {
        Document doc(instance.inputContextManager());
        fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
        engine.activate(entries.front(), in);
        auto send = [&](fcitx::Key key) {
            fcitx::KeyEvent event(&doc, key);
            engine.keyEvent(entries.front(), event);
            return event.accepted();
        };
        auto typeQuery = [&] {
            for (const char c : std::string(query.input))
                check(send(fcitx::Key(std::string(1, c))), "auxiliary navigation query accepted");
        };
        typeQuery();
        auto &controller = engine.state(&doc)->controller();
        check(controller.page().items.size() > 1 && controller.page().items[0].text == query.first &&
                  controller.page().items[1].text == query.second,
              "auxiliary arrow fixture has two distinct candidates");
        check(send(fcitx::Key(FcitxKey_Down)) && controller.page().cursor == 1,
              "Down selects the next auxiliary candidate");
        check(send(fcitx::Key(FcitxKey_Up)) && controller.page().cursor == 0,
              "Up selects the previous auxiliary candidate");
        check(send(fcitx::Key(FcitxKey_Return)) && doc.text == query.first,
              "Up-selected auxiliary candidate commits");
        typeQuery();
        check(send(fcitx::Key(FcitxKey_Down)) && send(fcitx::Key(FcitxKey_space)) &&
                  doc.text == std::string(query.first) + query.second,
              "Down-selected auxiliary candidate commits");
    }
#ifdef MODERNIME_HAS_LIBIME_PINYIN
    Document doc(instance.inputContextManager());
    fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
    engine.activate(entries.front(), in);
    auto send = [&](fcitx::Key key) {
        fcitx::KeyEvent event(&doc, key);
        engine.keyEvent(entries.front(), event);
        return event.accepted();
    };
    for (const char c : std::string("ni")) send(fcitx::Key(std::string(1, c)));
    auto &controller = engine.state(&doc)->controller();
    check(controller.page().pageBoundaries.size() > 1, "pinyin arrow fixture spans multiple pages");
    const auto nextPage = controller.page().pageBoundaries[1].begin;
    check(send(fcitx::Key(FcitxKey_Down)) && controller.page().cursor == nextPage,
          "ordinary pinyin Down still moves a whole page");
    check(send(fcitx::Key(FcitxKey_Up)) && controller.page().cursor == 0,
          "ordinary pinyin Up still returns to the previous page");
#endif
}

void testPairSurvivesClientReset(fcitx::Instance &instance) {
    fcitx5::ModernIMEInputMethod engine(&instance.addonManager());
    const auto entries = engine.listInputMethods();
    const auto &entry = entries.front();
    Document doc(instance.inputContextManager());
    // GTK's legacy cursor fallback sends Reset after processing forwarded Left.
    doc.setCapabilityFlags(fcitx::CapabilityFlag::SurroundingText);
    fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
    engine.activate(entry, in);
    auto send = [&](fcitx::Key key) {
        fcitx::KeyEvent event(&doc, key); engine.keyEvent(entry, event);
    };
    send(fcitx::Key(FcitxKey_parenleft));
    check(doc.text == "（）" && doc.cursor == 1, "legacy pair positions caret inside");
    fcitx::InputContextEvent reset(&doc, fcitx::EventType::InputContextReset);
    engine.reset(entry, reset);
    for (const char c : std::string("nihao")) send(fcitx::Key(std::string(1, c)));
    send(fcitx::Key(FcitxKey_space));
    check(doc.text == "（你好）" && doc.cursor == 3, "candidate commits inside the owned pair");
    send(fcitx::Key(FcitxKey_parenright));
    check(doc.text == "（你好）" && doc.cursor == 4, "client preedit reset preserves generated closer ownership");
    doc.text.clear(); doc.cursor = 0; doc.sync();
    send(fcitx::Key(FcitxKey_parenleft));
    fcitx::InputContextEvent out(&doc, fcitx::EventType::InputContextFocusOut);
    engine.reset(entry, out);
    send(fcitx::Key(FcitxKey_parenright));
    check(doc.text == "（））", "focus reset still drops generated pair ownership");
}
void testUnderscoreKeepsRawEnglish(fcitx::Instance &instance) {
    fcitx5::ModernIMEInputMethod engine(&instance.addonManager());
    const auto entries = engine.listInputMethods();
    Document doc(instance.inputContextManager());
    fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
    engine.activate(entries.front(), in);
    auto send = [&](fcitx::Key key) {
        fcitx::KeyEvent event(&doc, key); engine.keyEvent(entries.front(), event); return event.accepted();
    };
    auto type = [&](std::string_view s) { for (char c : s) send(fcitx::Key(std::string(1,c))); };
    type("inter");
    auto &controller = engine.state(&doc)->controller();
    const auto completion = std::find_if(controller.page().items.begin(), controller.page().items.end(),
        [](const auto &item) { return item.text == "interface"; });
    check(completion != controller.page().items.end(), "English completion is recalled");
    controller.moveCursor(std::distance(controller.page().items.begin(), completion));
    check(controller.page().items[controller.page().cursor].text == "interface", "expanded English completion is selected before underscore");
    check(send(fcitx::Key(FcitxKey_underscore)) && doc.text == "inter_" && controller.page().rawInput.empty(),
          "underscore commits typed English prefix rather than completion");
    type("name"); send(fcitx::Key(FcitxKey_underscore));
    check(doc.text == "inter_name_", "identifier continuation keeps raw spelling");
    doc.text.clear(); doc.cursor = 0; doc.sync(); controller.reset();
#ifdef MODERNIME_HAS_LIBIME_PINYIN
    type("foo");
    const auto chinese = std::find_if(controller.page().items.begin(), controller.page().items.end(),
        [](const auto &item) { return item.text == "佛"; });
    check(chinese != controller.page().items.end(), "foo recalls its competing Chinese candidate");
    controller.moveCursor(static_cast<int>(std::distance(controller.page().items.begin(), chinese)) -
                          static_cast<int>(controller.page().cursor));
    send(fcitx::Key(FcitxKey_underscore, fcitx::KeyState::Shift));
    type("bar"); send(fcitx::Key(FcitxKey_Return));
    check(doc.text == "foo_bar", "underscore keeps raw identifier even with a Chinese candidate selected");
    doc.text.clear(); doc.cursor = 0; doc.sync(); controller.reset();
#endif
    type("nihao"); send(fcitx::Key(FcitxKey_underscore));
    check(doc.text == "nihao_", "explicit identifier separator preserves spelling independent of pinyin validity");
    doc.text.clear(); doc.cursor = 0; doc.sync(); controller.reset();
    type("nihao"); send(fcitx::Key(FcitxKey_space)); send(fcitx::Key(FcitxKey_underscore));
    check(doc.text == "你好——", "underscore after confirmed Chinese still produces a dash");
}

void testCalculator(fcitx::Instance &instance) {
    fcitx5::ModernIMEInputMethod engine(&instance.addonManager());
    const auto entries = engine.listInputMethods();
    Document doc(instance.inputContextManager());
    fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
    engine.activate(entries.front(), in);
    auto send = [&](fcitx::Key key) {
        fcitx::KeyEvent event(&doc, key); engine.keyEvent(entries.front(), event); return event.accepted();
    };
    auto type = [&](std::string_view s) { for (char c : s) check(send(fcitx::Key(std::string(1,c))), "calculator input accepted"); };
    auto &controller = engine.state(&doc)->controller();
    type("v");
    const auto menu = controller.page();
    check(menu.items.size() == 5 && menu.items[2].text == "离线计算器 (V=)" &&
          menu.items[3].action == core::SelectionAction::OpenSymbols &&
          menu.items[4].action == core::SelectionAction::OpenFavoriteSymbols, "v menu keeps calculator after clipboard and appends symbol entries");
    core::CandidateSelectionRequest request;
    request.sessionId = menu.sessionId; request.displayGeneration = menu.displayGeneration;
    request.globalIndex = 2; request.expected = core::candidateIdentity(menu.items[2], menu);
    auto endpoint = controller.endpoint().lock();
    check(endpoint && endpoint->select(request) && controller.auxiliaryInputMode() == fcitx5::AuxiliaryInputMode::Calculator && doc.text.empty(),
          "clicking calculator opens query mode without committing its label");
    check(!endpoint->select(request), "stale v menu click cannot select a new result");
    type("6*7"); send(fcitx::Key(FcitxKey_Return));
    check(doc.text == "42", "calculator opened from menu commits computed result");
    doc.text.clear(); doc.cursor = 0; doc.sync();
    type("v"); send(fcitx::Key(FcitxKey_Tab)); send(fcitx::Key(FcitxKey_Tab)); send(fcitx::Key(FcitxKey_space));
    check(controller.auxiliaryInputMode() == fcitx5::AuxiliaryInputMode::Calculator && doc.text.empty(),
          "keyboard navigation opens calculator without repurposing numeric macro keys");
    send(fcitx::Key(FcitxKey_Escape));
    type("v=(2+3)*4");
    check(controller.auxiliaryInputMode() == fcitx5::AuxiliaryInputMode::Calculator &&
          controller.page().rawInput == "(2+3)*4" && controller.page().items.front().text == "20", "v= preserves digits and operators and evaluates precedence");
    check(send(fcitx::Key(FcitxKey_Return)) && doc.text == "20" && !controller.auxiliaryInputActive(), "enter commits result and returns to Chinese");
    type("v=0.1+0.2=");
    check(doc.text == "200.3" && !controller.auxiliaryInputActive(), "trailing equals commits decimal result");
    type("v=1/0");
    check(send(fcitx::Key(FcitxKey_space)) && doc.text == "200.3" && controller.auxiliaryInputActive(), "division error cannot commit hint or expression");
    send(fcitx::Key(FcitxKey_BackSpace)); type("2");
    check(controller.page().items.front().text == "0.5" && controller.select(0) && doc.text == "200.30.5", "invalid expression can be edited and result clicked");
    type("v=42"); send(fcitx::Key(FcitxKey_Escape));
    check(doc.text == "200.30.5" && !controller.auxiliaryInputActive(), "escape cancels calculator");
    type("v123");
    check(!controller.auxiliaryInputActive() && controller.page().rawInput == "v123", "existing numeric macro stays available");
    controller.reset();
}

void testSymbolSearch(fcitx::Instance &instance) {
    fcitx5::ModernIMEInputMethod engine(&instance.addonManager());
    const auto entries = engine.listInputMethods();
    Document doc(instance.inputContextManager());
    fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
    engine.activate(entries.front(), in);
    auto send = [&](fcitx::Key stroke) { fcitx::KeyEvent event(&doc, stroke); engine.keyEvent(entries.front(), event); return event.accepted(); };
    auto type = [&](std::string_view s) { for (char c : s) check(send(fcitx::Key(std::string(1,c))), "symbol query accepted"); };
    type("v;jiantou");
    auto &controller = engine.state(&doc)->controller();
    check(controller.auxiliaryInputMode() == fcitx5::AuxiliaryInputMode::Symbols && !controller.page().items.empty(), "v; opens offline symbol query");
    check(controller.setSymbolFilter("arrows", false), "category filtering API");
    const auto expected = controller.page().items.front().text;
    const auto old = controller.page();
    core::CandidateSelectionRequest stale{old.sessionId, old.displayGeneration, 0, core::candidateIdentity(old.items[0], old)};
    send(fcitx::Key(FcitxKey_z));
    check(!controller.select(stale), "changed symbol query rejects old selection");
    send(fcitx::Key(FcitxKey_BackSpace));
    check(send(fcitx::Key(FcitxKey_1)) && doc.text == expected && !controller.auxiliaryInputActive(), "symbol number selection commits generated result");
    type("v");
    bool opened = false;
    for (std::size_t n = 0; n < controller.page().items.size(); ++n)
        if (controller.page().items[n].action == core::SelectionAction::OpenFavoriteSymbols) { opened = controller.select(n); break; }
    check(opened && controller.auxiliaryInputMode() == fcitx5::AuxiliaryInputMode::Symbols, "v menu opens favorite symbols");
    check(send(fcitx::Key(FcitxKey_Return)) && doc.text == expected && controller.auxiliaryInputActive(), "empty favorite hint cannot commit");
    send(fcitx::Key(FcitxKey_Escape));
    type("v;xyzxyz"); send(fcitx::Key(FcitxKey_space));
    check(doc.text == expected && controller.auxiliaryInputActive(), "no-match hint cannot commit");
    controller.reset();
}

void testComponentLookup(fcitx::Instance &instance) {
    fcitx5::ModernIMEInputMethod engine(&instance.addonManager());
    const auto entries = engine.listInputMethods();
    const auto &entry = entries.front();
    Document doc(instance.inputContextManager());
    fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
    engine.activate(entry, in);
    auto send = [&](fcitx::Key key) {
        fcitx::KeyEvent event(&doc, key); engine.keyEvent(entry, event); return event.accepted();
    };
    auto type = [&](std::string_view s) { for (char c : s) check(send(fcitx::Key(std::string(1,c))), "component input accepted"); };
    type("u+mumu");
    auto &controller = engine.state(&doc)->controller();
    check(controller.auxiliaryInputMode() == fcitx5::AuxiliaryInputMode::ComponentLookup, "u+ explicitly opens lookup");
    check(controller.page().items.front().text == "林", "component pinyin recalls character");
    const auto oldPage = controller.page();
    core::CandidateSelectionRequest stale{oldPage.sessionId, oldPage.displayGeneration, 0,
        core::candidateIdentity(oldPage.items.front(), oldPage)};
    send(fcitx::Key(FcitxKey_m));
    check(!controller.select(stale) && doc.text.empty(), "edited query rejects stale selection");
    send(fcitx::Key(FcitxKey_BackSpace));
    check(send(fcitx::Key(FcitxKey_1)) && doc.text == "林" && !controller.auxiliaryInputActive(), "digit commits lookup without passing through provider");
    type("u+xyz");
    check(send(fcitx::Key(FcitxKey_Return)) && doc.text == "林" && controller.auxiliaryInputActive(), "missing query does not commit hint or raw input");
    send(fcitx::Key(FcitxKey_Escape));
    type("u+mumumu");
    check(controller.select(0) && doc.text == "林森", "candidate click shares validated selection path");
    type("u+riyue");
    controller.setSensitive(true);
    check(!controller.auxiliaryInputActive() && doc.text == "林森", "sensitive transition cancels lookup");
    controller.setSensitive(false);
    type("ni");
    check(!controller.handle({fcitx5::KeyKind::OpenComponentLookup}) && controller.page().rawInput == "ni", "lookup preserves unrelated Chinese composition");
    controller.reset();
}

void testShiftUppercaseLeftRightAndFallbackPairs(fcitx::Instance &instance) {
    fcitx5::ModernIMEInputMethod engine(&instance.addonManager());
    const auto entries = engine.listInputMethods();
    const auto &entry = entries.front();
    Document doc(instance.inputContextManager(), "electron-like");
    doc.setCapabilityFlags(fcitx::CapabilityFlags{}); // No SurroundingText / No CommitWithCursor
    fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
    engine.activate(entry, in);
    auto send = [&](fcitx::Key key) {
        fcitx::KeyEvent event(&doc, key);
        engine.keyEvent(entry, event);
        return event.accepted();
    };
    auto release = [&](fcitx::Key key) {
        fcitx::KeyEvent event(&doc, key, true);
        engine.keyEvent(entry, event);
        return event.accepted();
    };
    // 1. Shift + L enters composition cleanly and Shift release does not toggle to EN.
    check(!send(fcitx::Key(FcitxKey_Shift_L)), "modifier press passes through");
    check(send(fcitx::Key(FcitxKey_L, fcitx::KeyState::Shift)), "Shift+L enters composition");
    check(!release(fcitx::Key(FcitxKey_Shift_L)), "Shift release passes through");
    auto &controller = engine.state(&doc)->controller();
    check(controller.active(), "Shift+L keeps Chinese mode active");
    check(controller.page().preedit == "L" && !controller.page().items.empty() &&
              controller.page().items.front().text == "L",
          "Shift+L sets preedit L and candidate 1=L");
    for (const char c : std::string("inux")) {
        check(send(fcitx::Key(std::string(1, c))), "continue typing Linux");
    }
    check(controller.page().preedit == "Linux" &&
              controller.page().items.front().text == "Linux",
          "Shift+L+inux preserves Linux inside preedit");
    check(send(fcitx::Key(FcitxKey_space)) && doc.text == "Linux",
          "space commits Linux inside composition");

    // 2. Fallback auto-pair without SurroundingText (survives Shift modifier!).
    doc.text.clear();
    doc.cursor = 0;
    // External document clearing is invisible without SurroundingText. Model
    // the application's real IM reset so the just-committed Linux token is
    // not mistaken for text at the new cursor. All original assertions remain.
    fcitx::InputContextEvent documentReset(&doc, fcitx::EventType::InputContextReset);
    engine.reset(entry, documentReset);
    check(!send(fcitx::Key(FcitxKey_Shift_L)), "Shift press before quote preserves fallback context");
    check(send(fcitx::Key(FcitxKey_quotedbl, fcitx::KeyState::Shift)),
          "Shift+quote inserts Chinese quote pair in !SurroundingText app");
    check(doc.text == "“”" && doc.cursor == 1, "quote pair commits opener+closer with cursor inside");
    check(!send(fcitx::Key(FcitxKey_Shift_L)), "Shift press before closing quote keeps auto-pair");
    check(send(fcitx::Key(FcitxKey_quotedbl, fcitx::KeyState::Shift)),
          "closing quote steps over closer instead of inserting duplicate");
    check(doc.text == "“”" && doc.cursor == 2, "cursor stepped past closer");
    check(send(fcitx::Key(FcitxKey_parenleft, fcitx::KeyState::Shift)), "open paren pair in !SurroundingText");
    check(doc.text == "“”（" "）" && doc.cursor == 3, "paren pair inserted");
    check(send(fcitx::Key(FcitxKey_BackSpace)) && doc.text == "“”" && doc.cursor == 2,
          "immediate backspace deletes empty fallback pair");

    // 3. Left/Right candidate cursor movement in composition.
    for (const char c : std::string("nihao")) {
        check(send(fcitx::Key(std::string(1, c))), "type nihao");
    }
    check(controller.page().cursor == 0 && controller.page().items.size() > 1,
          "initial candidate cursor at 0");
    check(send(fcitx::Key(FcitxKey_Right)) && controller.page().cursor == 1,
          "Right moves candidate highlight to index 1");
    check(send(fcitx::Key(FcitxKey_Left)) && controller.page().cursor == 0,
          "Left moves candidate highlight back to index 0");
    send(fcitx::Key(FcitxKey_Escape));
    engine.deactivate(entry, in);
}


// Real key dispatch, including the application's handling of printable keys
// the input method deliberately passes through.
void testExplicitUppercaseLiteralPunctuation(fcitx::Instance &instance) {
    struct Case {
        const char *keys;
        const char *expected;
        bool surrounding;
    };
    for (const auto &probe : {
        Case{"ABC+DEF-XYZ.", "ABC+DEF-XYZ.", true},
        Case{"ABC=DEF,", "ABC=DEF,", true},
        Case{"USB(CPU)", "USB(CPU)", true},
        Case{"HTTP://EXAMPLE.COM", "HTTP://EXAMPLE.COM", false},
        Case{"nihao,", "你好，", true}}) {
        fcitx5::ModernIMEInputMethod engine(&instance.addonManager());
        const auto entries = engine.listInputMethods();
        const auto &entry = entries.front();
        Document doc(instance.inputContextManager(), "typing-test");
        if (!probe.surrounding) doc.setCapabilityFlags(fcitx::CapabilityFlags{});
        fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
        engine.activate(entry, in);
        auto &controller = engine.state(&doc)->controller();
        auto send = [&](fcitx::Key key, bool release = false) {
            fcitx::KeyEvent event(&doc, key, release);
            engine.keyEvent(entry, event);
            return event.accepted();
        };
        for (char ch : std::string_view(probe.keys)) {
            const bool shift = (ch >= 'A' && ch <= 'Z') ||
                std::string_view(":!@#$%^&*()_+{}|\"<>?").find(ch) !=
                    std::string_view::npos;
            if (shift) send(fcitx::Key(FcitxKey_Shift_L));
            const auto key = fcitx::Key(
                static_cast<fcitx::KeySym>(static_cast<unsigned char>(ch)),
                shift ? fcitx::KeyStates(fcitx::KeyState::Shift) : fcitx::KeyStates());
            if (!send(key)) doc.commitString(std::string(1, ch));
            if (shift) send(fcitx::Key(FcitxKey_Shift_L), true);
        }
        if (!controller.page().rawInput.empty())
            check(send(fcitx::Key(FcitxKey_Return)), "explicit finish for pending literal");
        check(controller.page().rawInput.empty(), "literal punctuation commits pending input");
        check(doc.text == probe.expected, probe.keys);
        check(controller.active(), "literal punctuation never toggles Chinese mode");
        engine.deactivate(entry, in);
    }
    // Do not infer English punctuation from surrounding text after the host
    // revokes the capability but leaves its old buffer valid.
    fcitx5::ModernIMEInputMethod engine(&instance.addonManager());
    const auto entries = engine.listInputMethods();
    const auto &entry = entries.front();
    Document doc(instance.inputContextManager(), "typing-test");
    doc.surroundingText().setText("ABC", 3, 3);
    doc.setCapabilityFlags(fcitx::CapabilityFlags{});
    fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
    engine.activate(entry, in);
    fcitx::KeyEvent comma(&doc, fcitx::Key(FcitxKey_comma));
    engine.keyEvent(entry, comma);
    check(comma.accepted() && doc.text == "，",
          "revoked surrounding capability cannot leak stale ASCII context");
    engine.deactivate(entry, in);

    Document chinese(instance.inputContextManager(), "typing-test");
    fcitx::InputContextEvent chineseIn(&chinese, fcitx::EventType::InputContextFocusIn);
    engine.activate(entry, chineseIn);
    auto &controller = engine.state(&chinese)->controller();
    for (char ch : std::string_view("ni")) {
        fcitx::KeyEvent event(&chinese, fcitx::Key(std::string(1, ch)));
        engine.keyEvent(entry, event);
        check(event.accepted(), "Chinese pinyin accepted");
    }
    check(controller.page().items.size() > 1, "Chinese list can paginate");
    controller.setPageBoundaries({{0, 1}, {1, controller.page().items.size()}});
    fcitx::KeyEvent next(&chinese, fcitx::Key(FcitxKey_equal));
    engine.keyEvent(entry, next);
    check(next.accepted() && controller.page().rawInput == "ni" &&
          controller.currentPageIndex() == 1 && chinese.text.empty(),
          "normal Chinese equal key still navigates without committing input");
    engine.deactivate(entry, chineseIn);
}


// Compare committed document and current preedit via the real Fcitx key path.
// This includes ASCII keys deliberately forwarded to the application.
void testStructuredLiteralInput(fcitx::Instance &instance) {
    unsigned failures = 0;
    auto expect = [&](bool ok, std::string_view message) {
        if (!ok) { std::cerr << "structured input: " << message << '\n'; ++failures; }
    };
    const auto withEditor = [&](bool surrounding, const auto &exercise) {
        fcitx5::ModernIMEInputMethod engine(&instance.addonManager());
        const auto entries = engine.listInputMethods();
        const auto &entry = entries.front();
        Document doc(instance.inputContextManager(), "structured-input-test");
        if (!surrounding) doc.setCapabilityFlags(fcitx::CapabilityFlags{});
        fcitx::InputContextEvent in(&doc, fcitx::EventType::InputContextFocusIn);
        engine.activate(entry, in);
        auto &controller = engine.state(&doc)->controller();
        auto send = [&](fcitx::Key key, bool release = false) {
            fcitx::KeyEvent event(&doc, key, release);
            engine.keyEvent(entry, event);
            return event.accepted();
        };
        auto type = [&](std::string_view keys) {
            for (char ch : keys) {
                const bool shift = (ch >= 'A' && ch <= 'Z') ||
                    std::string_view(":!@#$%^&*()_+{}|\"<>?").find(ch) != std::string_view::npos;
                if (shift) send(fcitx::Key(FcitxKey_Shift_L));
                const auto key = fcitx::Key(static_cast<fcitx::KeySym>(static_cast<unsigned char>(ch)),
                    shift ? fcitx::KeyStates(fcitx::KeyState::Shift) : fcitx::KeyStates());
                if (!send(key)) doc.commitString(std::string(1, ch));
                if (shift) send(fcitx::Key(FcitxKey_Shift_L), true);
            }
        };
        auto reset = [&](bool refocus = false) {
            if (refocus) {
                fcitx::InputContextEvent out(&doc, fcitx::EventType::InputContextFocusOut);
                engine.deactivate(entry, out);
                doc.focusOut();
                doc.focusIn();
                engine.activate(entry, in);
            } else {
                fcitx::InputContextEvent event(&doc, fcitx::EventType::InputContextReset);
                engine.reset(entry, event);
            }
        };
        exercise(doc, controller, send, type, reset);
        engine.deactivate(entry, in);
    };
    // A deliberately capitalized complete ASCII identity followed by a
    // number continues the typed identifier; digit-selection remains Chinese.
    for (const auto keys : {"USB3", "USB3.0", "IPv6", "H2O",
                            "RTX4090", "Python3", "HTTP2"}) {
        withEditor(true, [&](auto &doc, auto &ctrl, auto &send, auto &type, auto &) {
            const std::string_view all(keys);
            const auto number = all.find_first_of("0123456789");
            type(all.substr(0, number));
            type(all.substr(number));
            const auto label = std::string(keys);
            expect(doc.text.empty() && ctrl.page().rawInput == keys, label + ": digits remain editable");
            expect(ctrl.page().items.size() == 1 && ctrl.page().items[0].text == keys,
                   label + ": one exact identifier");
            send(fcitx::Key(FcitxKey_Return));
            expect(doc.text == keys && ctrl.page().rawInput.empty(), label + ": commits unchanged");
        });
    }
    withEditor(false, [&](auto &doc, auto &ctrl, auto &send, auto &type, auto &) {
        type("USB3");
        expect(doc.text.empty() && ctrl.structuredLiteralMode(), "no-surrounding identifier remains editable");
        send(fcitx::Key(FcitxKey_BackSpace));
        type("4");
        expect(ctrl.page().rawInput == "USB4", "identifier digit can be edited");
        send(fcitx::Key(FcitxKey_Return));
        type("nihao1");
        expect(doc.text == "USB4你好", "identifier confirmation restores ordinary numeric selection");
    });
    withEditor(true, [&](auto &, auto &ctrl, auto &, auto &type, auto &) {
        fcitx5::ControllerOptions options;
        options.smartPunctuation = false;
        ctrl.setOptions(options);
        type("USB3");
        expect(!ctrl.structuredLiteralMode(), "disabled smart input keeps existing digit selection");
    });
    withEditor(true, [&](auto &doc, auto &ctrl, auto &send, auto &type, auto &) {
        type("Python");
        expect(ctrl.page().items.size() >= 2, "existing spelling alternatives remain available");
        if (ctrl.page().items.size() < 2) return;
        const auto alternative = ctrl.page().items[1].text;
        expect(ctrl.handle({fcitx5::KeyKind::NextCandidate}) && ctrl.page().cursor == 1,
               "explicit navigation selects an alternative");
        send(fcitx::Key(FcitxKey_2));
        expect(doc.text == alternative && ctrl.page().rawInput.empty(),
               "navigation preserves explicit numbered spelling selection");
    });
    // A genuine mixed-language lexical candidate must remain selectable
    // by its existing number. It is not an English spelling prediction.
    withEditor(true, [&](auto &doc, auto &ctrl, auto &send, auto &type, auto &) {
        type("DockerRongQi");
        const auto &page = ctrl.page();
        const auto it = std::find_if(page.items.begin(), page.items.end(),
            [](const auto &item) { return item.text == "Docker容器"; });
        expect(it != page.items.end(), "existing mixed-language word is available");
        if (it == page.items.end()) return;
        const auto i = static_cast<std::size_t>(std::distance(page.items.begin(), it));
        expect(i < 9, "existing mixed-language word is on the numeric first page");
        if (i >= 9) return;
        const auto n = page.items.size();
        if (n <= 9) ctrl.setPageBoundaries({{0, n}});
        else ctrl.setPageBoundaries({{0, 9}, {9, n}});
        send(fcitx::Key(static_cast<fcitx::KeySym>(FcitxKey_1 + i)));
        expect(doc.text == "Docker容器" && ctrl.page().rawInput.empty(),
               "number selects genuine mixed-language word, not literal continuation");
    });
    for (const auto keys : {"www.example.com", "https://dev.example.net/a?q=1",
                            "HTTP://EXAMPLE.COM:8080", "USER@Example.COM",
                            "ABC+DEF-XYZ."}) {
        for (bool surrounding : {true, false}) {
            withEditor(surrounding, [&](auto &doc, auto &ctrl, auto &send, auto &type, auto &) {
                type(keys);
                const auto label = std::string(keys) + (surrounding ? " with context" : " without context");
                expect(doc.text.empty() && ctrl.page().rawInput == keys, label + ": stays editable as one token");
                expect(ctrl.page().items.size() == 1 && ctrl.page().items[0].text == keys,
                       label + ": one exact candidate");
                send(fcitx::Key(FcitxKey_Return));
                expect(doc.text == keys && ctrl.page().rawInput.empty(), label + ": commits exactly once");
                expect(ctrl.active(), label + ": retains Chinese mode");
            });
        }
    }
    withEditor(true, [&](auto &doc, auto &ctrl, auto &send, auto &type, auto &) {
        type("www.example.com");
        send(fcitx::Key(FcitxKey_Left));
        send(fcitx::Key(FcitxKey_BackSpace));
        type("a");
        expect(ctrl.page().rawInput == "www.example.cam" && doc.text.empty(), "middle edit is reversible");
        expect(ctrl.select(0) && doc.text == "www.example.cam", "click uses current exact candidate");
        type("www.cancel.net");
        send(fcitx::Key(FcitxKey_Escape));
        expect(ctrl.page().rawInput.empty() && doc.text == "www.example.cam", "escape cancels full pending literal");
        type("https://example.net");
        doc.setCapabilityFlags(fcitx::CapabilityFlag::Password);
        send(fcitx::Key(FcitxKey_Escape));
        expect(ctrl.page().rawInput.empty() && doc.text == "www.example.cam", "sensitive transition drops literal");
    });
    // A context-free client can verify only the contiguous bare-key run.
    for (const auto &[keys, expected] : {
             std::pair{"192.168.10.0/24", "192.168.10.0/24"},
             std::pair{"0.0.0.0/0", "0.0.0.0/0"},
             std::pair{"255.255.255.255/32", "255.255.255.255/32"},
             std::pair{"172.16.12.10/31", "172.16.12.10/31"},
             std::pair{"256.168.1.0/24", "256.168.1.0、24"},
             std::pair{"1.2.3.4.5/24", "1.2.3.4.5、24"},
             std::pair{"01.2.3.4/24", "01.2.3.4、24"},
             std::pair{"1.2.3/24", "1.2.3、24"},
             std::pair{"1/2", "1、2"},
             std::pair{"2026/12/24", "2026、12、24"},
             std::pair{"1.2.3.4/24/5", "1.2.3.4/24、5"}}) {
        withEditor(false, [&](auto &doc, auto &, auto &, auto &type, auto &) {
            type(keys);
            expect(doc.text == expected, std::string(keys) + " preserves only a canonical IPv4 separator");
        });
    }
    withEditor(false, [&](auto &doc, auto &, auto &, auto &type, auto &reset) {
        type("192.168.0.1"); reset(); type("/");
        expect(doc.text == "192.168.0.1、", "reset invalidates bare address evidence");
    });
    withEditor(false, [&](auto &doc, auto &, auto &, auto &type, auto &reset) {
        type("192.168.0.1"); reset(true); type("/");
        expect(doc.text == "192.168.0.1、", "focus boundary invalidates bare address evidence");
    });
    withEditor(false, [&](auto &doc, auto &, auto &send, auto &type, auto &) {
        type("192.168.0.1"); send(fcitx::Key(FcitxKey_Left)); type("/");
        expect(doc.text.ends_with("、"), "navigation invalidates bare address evidence");
    });
    withEditor(false, [&](auto &doc, auto &ctrl, auto &, auto &type, auto &) {
        fcitx5::ControllerOptions options;
        options.punctuationOverrides = {{'/', "／"}};
        ctrl.setOptions(options);
        type("192.168.0.1/24");
        expect(doc.text == "192.168.0.1／24", "custom separator wins even on IPv4");
    });
    withEditor(false, [&](auto &doc, auto &ctrl, auto &, auto &type, auto &) {
        fcitx5::ControllerOptions options;
        options.smartPunctuation = false;
        ctrl.setOptions(options);
        type("192.168.0.1/24");
        expect(doc.text == "192。168。0。1、24", "disabled smart punctuation keeps prior behavior");
    });
    withEditor(false, [&](auto &doc, auto &ctrl, auto &, auto &type, auto &) {
        type("192.168.0.1"); ctrl.setSensitive(true); ctrl.setSensitive(false); type("/");
        expect(doc.text == "192.168.0.1、", "sensitive boundary invalidates bare address evidence");
    });
    withEditor(false, [&](auto &doc, auto &, auto &, auto &type, auto &) {
        type("192.168.0.1/24nihao1");
        expect(doc.text == "192.168.0.1/24你好", "bare address never intercepts Chinese candidate number");
    });
    withEditor(false, [&](auto &doc, auto &ctrl, auto &, auto &type, auto &reset) {
        type("3.14");
        expect(doc.text == "3.14" && ctrl.page().rawInput.empty(), "bare decimal without surrounding text");
        type("12:30");
        expect(doc.text == "3.1412:30", "bare clock time without surrounding text");
        type("3");
        reset(); // External client reset makes the last key unavailable as evidence.
        type(".");
        expect(doc.text.ends_with("3。"), "reset cannot carry old numeric intent");
        type("nihao,");
        expect(doc.text.ends_with("你好，"), "Chinese punctuation remains full width");
    });
    withEditor(true, [&](auto &doc, auto &ctrl, auto &send, auto &type, auto &reset) {
        type("www.uncommitted.net");
        reset();
        expect(doc.text.empty() && ctrl.page().rawInput.empty(), "external reset drops pending literal");
        type("ni");
        ctrl.setPageBoundaries({{0, 1}, {1, ctrl.page().items.size()}});
        send(fcitx::Key(FcitxKey_equal));
        expect(ctrl.currentPageIndex() == 1 && doc.text.empty(), "Chinese equal key still paginates");
        send(fcitx::Key(FcitxKey_Escape));
        type("nihao1");
        expect(doc.text == "你好", "Chinese numeric candidate selection still works");
    });

    withEditor(true, [&](auto &doc, auto &ctrl, auto &, auto &type, auto &) {
        fcitx5::ControllerOptions options;
        options.smartPunctuation = false;
        ctrl.setOptions(options);
        type("www.");
        expect(!ctrl.auxiliaryInputActive() && !doc.text.empty(), "disabled smart punctuation retains ordinary input");
    });
    withEditor(true, [&](auto &doc, auto &ctrl, auto &send, auto &type, auto &) {
        fcitx5::ControllerOptions options;
        options.punctuationOverrides = {{':', "："}, {',', "、"}};
        ctrl.setOptions(options);
        type("HTTP:");
        expect(!ctrl.auxiliaryInputActive() && doc.text == "HTTP：", "explicit punctuation override prevents automatic entry");
        type("www.example.com,");
        expect(!ctrl.auxiliaryInputActive() && doc.text == "HTTP：www.example.com、",
               "explicit mapping also terminates the pending automatic token");
        type("www.example.com");
        send(fcitx::Key(FcitxKey_space));
        expect(doc.text.ends_with("www.example.com") && !ctrl.auxiliaryInputActive(),
               "space selects automatic candidate without inserting extra space");
        type("www.");
        for (int i = 0; i < 4; ++i) send(fcitx::Key(FcitxKey_BackSpace));
        type("nihao1");
        expect(doc.text.ends_with("www.example.com你好"), "deleting all literal bytes returns to normal Chinese");
    });
    check(failures == 0, "structured literal input regressions");
}

}

int main() {
    char root[] = "/tmp/modernime-typing-XXXXXX";
    check(mkdtemp(root), "isolated environment");
    setenv("XDG_CONFIG_HOME", root, 1); setenv("XDG_DATA_HOME", root, 1);
    char name[] = "typing-test"; char disabled[] = "--disable=all";
    char *args[] = {name, disabled, nullptr};
    optind = 0;
    {
        fcitx::Instance instance(2, args);
        instance.addonManager().registerDefaultLoader(nullptr);
        instance.initialize();
        testPairs(instance);
        testPairOwnershipAfterReportedExternalEdit(instance);
        testPairSurvivesUnseenDocumentRegion(instance);
        testPairSurvivesHostWindowShift(instance);
        testNestedPairNotificationOwnership(instance);
        testContextCacheHostEdits(instance);
        testSharedPairContextProjection(instance);
        testSmartPunctuation(instance);
        testApplicationModes(instance);
#ifdef MODERNIME_HAS_LIBIME_PINYIN
        testUndo(instance);
        testShiftUppercaseLeftRightAndFallbackPairs(instance);
        testExplicitUppercaseLiteralPunctuation(instance);
        testStructuredLiteralInput(instance);
#endif
        testTemporaryEnglish(instance);
        testTemporaryEnglishApplicationShortcuts(instance);
        testAuxiliaryArrowNavigation(instance);
        testComponentLookup(instance);
        testUnderscoreKeepsRawEnglish(instance);
        testPairSurvivesClientReset(instance);
        testCalculator(instance);
        testSymbolSearch(instance);
    }
    std::filesystem::remove_all(root);
}
