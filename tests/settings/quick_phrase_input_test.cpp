#include "modernime/settings/quick_phrase_store.h"
#include <fcitx/instance.h>
#include <fcitx/addonmanager.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputcontextmanager.h>
#include <fcitx/inputpanel.h>
#include <fcitx/candidatelist.h>
#include <fcitx/event.h>
#include <fcitx-config/configuration.h>
#include <fcitx-config/rawconfig.h>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <string_view>
#include <fstream>
#include <unistd.h>
using namespace modernime::settings;
class Context final : public fcitx::InputContext {
public:
    explicit Context(fcitx::InputContextManager &manager) : InputContext(manager, "modernime-quickphrase-test") { created(); }
    ~Context() override { destroy(); }
    const char *frontend() const override { return "modernime-quickphrase-test"; }
    std::string committed;
private:
    void commitStringImpl(const std::string &text) override { committed += text; }
    void deleteSurroundingTextImpl(int, unsigned int) override {}
    void forwardKeyImpl(const fcitx::ForwardKeyEvent &) override {}
    void updatePreeditImpl() override {}
};
int main() {
    auto root = std::filesystem::temp_directory_path() / ("modernime-phrase-input-" + std::to_string(getpid()));
    setenv("XDG_DATA_HOME", (root / "data").c_str(), 1);
    setenv("XDG_CONFIG_HOME", (root / "config").c_str(), 1);
    const auto path = quickPhrasePath();
    const std::string text = " 地址 \\ A栋 \"前台\" ";
    assert(saveQuickPhrases(path, loadQuickPhrases(path), {{"zzmodernime", text}}).saved());
    // Fcitx native unquoted syntax ignores trailing whitespace. An unrelated
    // edit must not turn that syntax whitespace into literal committed text.
    const std::string unrelated = "MiXeD=Text with  spaces";
    const std::string literal = "  Literal spaces  ";
    std::ofstream(path, std::ios::app) << "zzother\t" << unrelated << "  \n"
                                     << "zzliteral\t\"" << literal << "\"\n";
    char program[] = "modernime-phrase-input-test";
    char disable[] = "--disable=all";
    char enable[] = "--enable=quickphrase";
    char *argv[]{program, disable, enable, nullptr};
    {
        fcitx::Instance instance(3, argv);
        instance.addonManager().registerDefaultLoader(nullptr);
        instance.initialize();
        auto *addon = instance.addonManager().addon("quickphrase", true);
        assert(addon);
        Context context(instance.inputContextManager());
        context.focusIn();
        const auto key = [&](const fcitx::Key &value) {
            fcitx::KeyEvent event(&context, value);
            context.keyEvent(event);
        };
        const auto trigger = [&](const char *shortcut = "Super+semicolon") { key(fcitx::Key(shortcut)); };
        const auto type = [&](std::string_view abbreviation = "zzmodernime") {
            for (const auto c : abbreviation) key(fcitx::Key(static_cast<fcitx::KeySym>(c)));
        };
        trigger(); type();
        const auto list = context.inputPanel().candidateList();
        assert(list && list->size() > 0);
        assert(list->candidate(0).text().toString().find(text) == 0);
        key(fcitx::Key(FcitxKey_space));
        assert(context.committed == text);
        trigger(); type("zzother"); key(fcitx::Key(FcitxKey_space));
        assert(context.committed == text + unrelated);
        trigger(); type("zzliteral"); key(fcitx::Key(FcitxKey_space));
        assert(context.committed == text + unrelated + literal);

        // Match the actual sub-config endpoint used by reloadQuickPhrases.
        // A user's custom trigger key and other addon options must survive it.
        fcitx::RawConfig config;
        addon->getConfig()->save(config);
        config.remove("TriggerKey");
        config["TriggerKey/0"] = "Alt+semicolon";
        config["Spell"] = "False";
        addon->setConfig(config);
        fcitx::RawConfig configured;
        addon->getConfig()->save(configured);
        const auto *configuredTrigger = configured.valueByPath("TriggerKey/0");
        const auto *configuredSpell = configured.valueByPath("Spell");
        assert(configuredTrigger && *configuredTrigger == "Alt+semicolon");
        assert(configuredSpell && *configuredSpell == "False");
        trigger("Alt+semicolon"); type("zzother"); key(fcitx::Key(FcitxKey_space));
        assert(context.committed == text + unrelated + literal + unrelated);
        context.committed.clear();

        auto snapshot = loadQuickPhrases(path);
        auto entries = snapshot.entries;
        entries.front().text = "已编辑";
        assert(saveQuickPhrases(path, snapshot, entries).saved());
        addon->setSubConfig("editor", {});
        fcitx::RawConfig reloaded;
        addon->getConfig()->save(reloaded);
        assert(configured == reloaded);
        trigger("Alt+semicolon"); type(); key(fcitx::Key(FcitxKey_1));
        assert(context.committed == "已编辑");
        trigger("Alt+semicolon"); type("zzother"); key(fcitx::Key(FcitxKey_space));
        assert(context.committed == "已编辑" + unrelated);
        trigger("Alt+semicolon"); type("zzliteral"); key(fcitx::Key(FcitxKey_space));
        assert(context.committed == "已编辑" + unrelated + literal);
        trigger("Alt+semicolon"); type(); key(fcitx::Key(FcitxKey_Escape));
        assert(context.committed == "已编辑" + unrelated + literal);
        // Keep the native full addon-reload coverage as well.
        instance.reloadAddonConfig("quickphrase");
        trigger("Alt+semicolon"); type("zzother"); key(fcitx::Key(FcitxKey_space));
        assert(context.committed == "已编辑" + unrelated + literal + unrelated);
    }
    std::filesystem::remove_all(root);
}
