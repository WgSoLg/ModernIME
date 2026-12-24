#include "modernime/fcitx5/engine.h"
#include "../core/native_pinyin_test_baseline.h"
#include "modernime/core/learning_store.h"
#include "modernime/core/candidate_filter.h"
#include "modernime/pinyin/pinyin_candidate_provider.h"
#include "modernime/pinyin/candidate_diagnostics.h"

#include <cstdlib>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace {

void assertTrue(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "pinyin engine integration test failed: " << message
                  << '\n';
        std::exit(EXIT_FAILURE);
    }
}

class TempDirectory {
public:
    TempDirectory() {
        auto pattern = (std::filesystem::temp_directory_path() /
                        "modernime-pinyin-engine-XXXXXX").string();
        if (mkdtemp(pattern.data()) == nullptr) {
            throw std::runtime_error("cannot create pinyin engine test directory");
        }
        path_ = pattern;
    }

    ~TempDirectory() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }

    const std::filesystem::path &path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

struct RecordingHost final : modernime::fcitx5::EngineHost {
    std::vector<modernime::core::CandidatePage> pages;
    std::vector<std::string> commits;

    void publishPage(const modernime::core::CandidatePage &page) override {
        pages.push_back(page);
    }

    void commit(std::string_view text) override { commits.emplace_back(text); }
};

std::size_t indexOf(const modernime::core::CandidatePage &page,
                    std::string_view text) {
    for (std::size_t index = 0; index < page.items.size(); ++index) {
        if (page.items[index].text == text) {
            return index;
        }
    }
    return page.items.size();
}

} // namespace

void testShuangpinController(const std::filesystem::path &directory) {
    modernime::pinyin::PinyinDataPaths paths;
    paths.learningStore = directory / "shuangpin.sqlite3";
    modernime::pinyin::PinyinProviderOptions options;
    options.learningEnabled = false;
    options.pinyinScheme = modernime::core::PinyinScheme::Xiaohe;
    modernime::pinyin::PinyinCandidateProvider provider(paths, options);
    RecordingHost host;
    modernime::fcitx5::ControllerOptions controllerOptions;
    controllerOptions.learningEnabled = false;
    modernime::fcitx5::ModernIMEController controller(host, &provider, controllerOptions);
    const auto type = [&](std::string_view input) {
        for (char c : input)
            assertTrue(controller.handle({modernime::fcitx5::KeyKind::Character, c, 0}), "double pinyin key handled");
    };
    type("nihcma");
    const auto index = indexOf(controller.page(), "你好");
    assertTrue(index < controller.page().items.size() && controller.select(index), "select double pinyin prefix");
    assertTrue(host.commits.back() == "你好" && controller.page().rawInput == "ma", "controller preserves double pinyin suffix");
    controller.reset();
    type("vi");
    assertTrue(controller.handle({modernime::fcitx5::KeyKind::Digit, 0, '1'}), "v initial supports number selection");
    assertTrue(host.commits.back() == "之" && controller.page().rawInput.empty(), "v initial is not a numeric macro");
    type("v123");
    assertTrue(controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0}) &&
               host.commits.back() == "壹佰贰拾叁元整", "explicit numeric macro remains usable");
    type("nihc");
    options.pinyinScheme = modernime::core::PinyinScheme::Ziranma;
    provider.applyOptions(options);
    controller.setOptions(controllerOptions);
    assertTrue(controller.page().rawInput == "nihc", "controller preserves scheme-switch composition");
    controller.handle({modernime::fcitx5::KeyKind::Backspace, 0, 0});
    type("k");
    assertTrue(controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0}) &&
               host.commits.back() == "你好", "editing after switch uses new scheme");

    // Regression: With shuangpinMode=true, typing 'v' then pressing Digit '1' or Punctuation '.'
    // selects candidate 1 or commits with '。' instead of entering V-mode money/decimal input.
    controllerOptions.shuangpinMode = true;
    controller.setOptions(controllerOptions);
    controller.reset();
    type("v");
    assertTrue(!controller.page().items.empty(), "v initial has candidates in shuangpin");
    const std::string topVCand = controller.page().items.front().text;
    assertTrue(controller.handle({modernime::fcitx5::KeyKind::Digit, 0, '1'}) &&
                   host.commits.back() == topVCand && controller.page().rawInput.empty(),
               "shuangpin v + Digit 1 selects first candidate instead of V-mode v1");
    type("v");
    assertTrue(controller.handle({modernime::fcitx5::KeyKind::Punctuation, '.', 0}) &&
                   controller.page().rawInput.empty() && host.commits.back() == "。",
               "shuangpin v + '.' commits candidate with full-width period instead of V-mode decimal");
}

void testColdPagingController(const std::filesystem::path &directory) {
    modernime::pinyin::PinyinDataPaths paths;
    paths.learningStore = directory / "cold-paging.sqlite3";
    modernime::pinyin::PinyinProviderOptions options;
    options.learningEnabled = false;
    modernime::pinyin::PinyinCandidateProvider provider(paths, options);
    RecordingHost host;
    modernime::fcitx5::ModernIMEController controller(host, &provider);
    for (const char c : std::string_view("zh"))
        controller.handle({modernime::fcitx5::KeyKind::Character, c, 0});
    const auto count = controller.page().items.size();
    assertTrue(controller.page().hasMoreCandidates, "controller receives continuation availability");
    for (std::size_t i = 1, pages = controller.page().pageBoundaries.size(); i < pages; ++i)
        assertTrue(controller.movePage(1), "browse existing pages");
    assertTrue(controller.movePage(1), "next page requests native tail");
    assertTrue(controller.page().items.size() > count && controller.page().cursor == count,
               "first newly exposed candidate is focused");
    const auto selected = controller.page().items[count];
    assertTrue(controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0}), "space commits cold selection");
    assertTrue(host.commits.back() == selected.text, "cold page commits exactly the displayed candidate");
    assertTrue(controller.page().rawInput == std::string("zh").substr(selected.consumedInputBytes),
               "cold page preserves unconsumed abbreviation");
    std::cout << "[PASS] controller cold page=" << selected.text << '\n';
}

void testLearnedSentenceController(const std::filesystem::path &directory) {
    modernime::pinyin::PinyinDataPaths paths;
    paths.learningStore = directory / "learned-sentence.sqlite3";
    modernime::pinyin::PinyinProviderOptions options;
    options.pinyinScheme = modernime::core::PinyinScheme::Xiaohe;
    modernime::pinyin::PinyinCandidateProvider provider(paths, options);
    modernime::core::CommitEvent term;
    term.text = "云汐引擎";
    term.fullPinyin = "yun'xi'yin'qing";
    term.rawKeystrokes = "yyxiybqk";
    term.consumedInputBytes = term.rawKeystrokes.size();
    term.timestampMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    for (int i = 0; i < 5; ++i) provider.onCommitEvent(term);
    RecordingHost host;
    modernime::fcitx5::ModernIMEController controller(host, &provider);
    const auto type = [&] {
        for (const char c : std::string_view("yyxiybqkhfhcys"))
            controller.handle({modernime::fcitx5::KeyKind::Character, c, 0});
    };
    type();
    const auto index = indexOf(controller.page(), "云汐引擎很好用");
    assertTrue(index < std::min<std::size_t>(5, controller.page().items.size()) && controller.select(index),
               "learned word participates in shuangpin sentence decoding and selection");
    assertTrue(host.commits.back() == "云汐引擎很好用" && controller.page().rawInput.empty(),
               "learned sentence commits with raw code consumption");
    controller.setSensitive(true);
    type();
    assertTrue(indexOf(controller.page(), "云汐引擎很好用") == controller.page().items.size(),
               "sensitive input excludes learned sentence vocabulary");
    std::cout << "[PASS] learned sentence controller, shuangpin and sensitive input\n";
}

void testKnownWordSentenceController(const std::filesystem::path &directory) {
    modernime::pinyin::PinyinDataPaths paths;
    paths.learningStore = directory / "known-word-sentence.sqlite3";
    const std::string input = "qingbangwochongqi";
    const auto type = [](auto &controller, std::string_view text) {
        for (const char c : text)
            controller.handle({modernime::fcitx5::KeyKind::Character, c, 0});
    };
    {
        modernime::pinyin::PinyinCandidateProvider provider(paths);
        RecordingHost host;
        modernime::fcitx5::ModernIMEController controller(host, &provider);
        type(controller, input);
        std::cout << "known-word sentence before: " << controller.page().items.front().text << std::endl;
        controller.reset();
        for (int i = 0; i < 5; ++i) {
            type(controller, "chongqi");
            const auto index = indexOf(controller.page(), "充气");
            assertTrue(index < controller.page().items.size() && controller.select(index),
                       "ordinary dictionary word is learned through actual selection");
        }
        assertTrue(provider.flush(), "word preference persists");
    }
    modernime::pinyin::PinyinCandidateProvider reopened(paths);
    RecordingHost host;
    modernime::fcitx5::ModernIMEController controller(host, &reopened);
    type(controller, input);
    const auto index = indexOf(controller.page(), "请帮我充气");
    std::cout << "known-word sentence after: " << controller.page().items.front().text
              << ", expected_index=" << index << std::endl;
    assertTrue(index == 0 && controller.currentPageIndex() == 0,
               "a known word preference promotes an unseen sentence to the first physical page after reopen");
    assertTrue(controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0}) &&
                   host.commits.back() == "请帮我充气" && controller.page().rawInput.empty(),
               "space commits the personalized sentence and consumes the complete input");
}

void testContextModelController(const std::filesystem::path &directory) {
    modernime::pinyin::PinyinDataPaths paths;
    paths.learningStore = directory / "context-model.sqlite3";
    modernime::pinyin::PinyinCandidateProvider provider(paths);
    RecordingHost host;
    modernime::fcitx5::ModernIMEController controller(host, &provider);
    for (const auto &[before, input, expected] : {
             std::tuple{"气球", "chongqi", "充气"},
             std::tuple{"他的", "shenqing", "神情"},
             std::tuple{"今天天气很好我们去公", "yuan", "园"}}) {
        controller.setContext(before, "");
        for (const char c : std::string_view(input))
            controller.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        assertTrue(controller.page().items.front().text == expected && controller.currentPageIndex() == 0,
                   "untrained context word is the selectable first candidate");
        controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0});
        assertTrue(host.commits.back() == expected && controller.page().rawInput.empty(),
                   "space commits contextual word and consumes all input");
        controller.reset();
    }
    controller.setContext("今天天气很好", "");
    for (const char c : std::string_view("womenqugongyuan"))
        controller.handle({modernime::fcitx5::KeyKind::Character, c, 0});
    controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0});
    assertTrue(host.commits.back() == "我们去公园", "commit the word before editing its last character");
    controller.setContext("今天天气很好我们去公园", "");
    assertTrue(!controller.handle({modernime::fcitx5::KeyKind::Backspace, 0, 0}),
               "backspace is passed to the editor after committing");
    controller.setContext("今天天气很好我们去公", "");
    for (const char c : std::string_view("yuan")) {
        controller.setContext("今天天气很好我们去公", "");
        controller.handle({modernime::fcitx5::KeyKind::Character, c, 0});
    }
    assertTrue(controller.page().items.front().text == "园" && controller.currentPageIndex() == 0,
               "finalizing deletion feedback preserves the host's current context");
    controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0});
    assertTrue(host.commits.back() == "园" && controller.page().rawInput.empty(),
               "space restores the deleted character with full consumption");
    controller.reset();
    const auto type = [&] {
        for (const char c : std::string_view("beijinghenmei"))
            controller.handle({modernime::fcitx5::KeyKind::Character, c, 0});
    };
    controller.setContext("故事的", "");
    type();
    assertTrue(controller.page().items.front().text == "背景很美", "host context reaches conditional decoding");
    controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0});
    assertTrue(host.commits.back() == "背景很美", "contextual sentence is committed through the controller");
    NativePinyinTestBaseline native;
    const bool resolute = native.hasAuditedResoluteProfile();
    const auto coldSentence = resolute ? native.candidate("beijinghenmei") : "北京很美";
    controller.setSensitive(true);
    controller.setContext("故事的", "");
    type();
    assertTrue(controller.page().items.front().text == coldSentence, "sensitive input does not inherit model or learned context");
    controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0});
    assertTrue(host.commits.back() == coldSentence, "sensitive input keeps ordinary conversion usable");
    if (resolute) {
        // The new model can produce “背景很美” even without surrounding text.
        // Use a separate, measured contrast to prove the privacy boundary.
        controller.reset(); controller.setSensitive(true);
        controller.setContext("今天天气很好我们去公", "");
        for (char c : std::string_view("yuan"))
            controller.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        const auto cold = native.candidate("yuan");
        assertTrue(cold != "园" && controller.page().items.front().text == cold,
                   "sensitive input discards a previously useful context");
        controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0});
        assertTrue(host.commits.back() == cold, "sensitive conversion commits the non-contextual candidate");
    }
    std::cout << "[PASS] contextual controller and sensitive boundary\n";
}


void testRightContextInvalidationController(const std::filesystem::path &directory) {
    using namespace modernime;
    using Kind = fcitx5::KeyKind;
    using Availability = fcitx5::ContextAvailability;
    struct EditHost final : fcitx5::EngineHost {
        fcitx5::TextEditContext document;
        std::vector<std::string> commits;
        bool exposeContext = true;
        void publishPage(const core::CandidatePage &) override {}
        void commit(std::string_view text) override {
            commits.emplace_back(text);
            document.before.append(text);
            for (unsigned char byte : text)
                if ((byte & 0xc0) != 0x80) ++document.cursor;
        }
        std::optional<fcitx5::TextEditContext> textEditContext() const override {
            if (!exposeContext) return std::nullopt;
            return document;
        }
    };

    const auto fixture = directory / "right-context-invalidation";
    std::filesystem::create_directories(fixture);
    pinyin::PinyinDataPaths paths;
    paths.learningStore = fixture / "isolated.sqlite3";
    paths.userDictionary = fixture / "absent-user.txt";
    paths.dictionaryPacks = fixture / "absent-packs";
    paths.bundledDictionaryPacks = fixture / "absent-bundled-packs";
    paths.extensionDictionary = MODERNIME_PINYIN_KNOWLEDGE_BUILD_BINARY;
    paths.hotwordDictionary = MODERNIME_PINYIN_HOTWORDS_BUILD_BINARY;
    paths.contextLanguageModel = MODERNIME_CONTEXT_MODEL_BUILD_BINARY;
    pinyin::PinyinProviderOptions options;
    fcitx5::ControllerOptions controllerOptions;
    auto shared = pinyin::PinyinCandidateProvider::createSharedResources(paths, options);

    const auto type = [](EditHost &host, fcitx5::ModernIMEController &controller,
                         std::string_view before, std::string_view after) {
        std::size_t cursor = 0;
        for (unsigned char byte : before)
            if ((byte & 0xc0) != 0x80) ++cursor;
        host.document = {std::string(before), std::string(after), cursor};
        controller.setContext(std::string(before), std::string(after));
        for (const char c : std::string_view("shishi"))
            assertTrue(controller.handle({Kind::Character, c, 0}), "right-context pinyin key handled");
        assertTrue(controller.page().rawInput == "shishi", "right-context input preserved");
    };
    const auto requestAt = [](const core::CandidatePage &page, std::size_t index) {
        assertTrue(index < page.items.size(), "right-context candidate exists");
        return core::CandidateSelectionRequest{page.sessionId, page.displayGeneration, index,
            core::candidateIdentity(page.items[index], page)};
    };
    const auto contextGain = [](pinyin::PinyinCandidateProvider &provider, std::string_view text) {
        const auto *diagnostics = provider.diagnostics();
        assertTrue(diagnostics != nullptr, "right-context diagnostics enabled");
        for (const auto &candidate : diagnostics->scored)
            if (candidate.text == text && candidate.consumed_input_bytes == 6)
                return candidate.context_bonus;
        return 0.0;
    };

    // Learn equal counts of two real homophones with distinct surrounding
    // text, via the normal selection/commit path in independent sessions.
    for (int repeat = 0; repeat < 3; ++repeat) {
        for (const auto &[before, after, target] : {
                 std::tuple{"", "方案", "实施"}, std::tuple{"", "证明", "事实"},
                 std::tuple{"这是", "", "事实"}, std::tuple{"关于", "", "实施"}}) {
            pinyin::PinyinCandidateProvider provider(shared, options);
            EditHost host;
            fcitx5::ModernIMEController controller(host, &provider, controllerOptions);
            type(host, controller, before, after);
            const auto request = requestAt(controller.page(), indexOf(controller.page(), target));
            assertTrue(request.expected.consumedInputBytes == 6 &&
                           controller.select(request) && controller.page().rawInput.empty() &&
                           host.commits == std::vector<std::string>{target} &&
                           host.document.before == std::string(before) + target &&
                           host.document.after == after && provider.flush(),
                       "real contextual choice commits the full identity and preserves the document");
        }
    }

    // Compare with a fresh provider on the same learned snapshot, not with a
    // hardcoded native top candidate that may differ between model versions.
    const auto freshFront = [&](bool learning, bool contextLearning, bool sensitive,
                                std::string_view after = "") {
        auto opts = options;
        opts.learningEnabled = learning;
        opts.contextLearningEnabled = contextLearning;
        auto copts = controllerOptions;
        copts.learningEnabled = learning;
        copts.contextLearningEnabled = contextLearning;
        pinyin::PinyinCandidateProvider provider(shared, opts);
        EditHost host;
        fcitx5::ModernIMEController controller(host, &provider, copts);
        if (sensitive) controller.setSensitive(true);
        type(host, controller, "", after);
        return requestAt(controller.page(), 0).expected;
    };

    for (const std::string_view mode : {"invalidated", "unavailable", "left-invalidated",
                                      "right-changed", "context-disabled", "learning-disabled",
                                      "sensitive", "focus-lost", "empty-invalidated"}) {
        pinyin::PinyinCandidateProvider provider(shared, options);
        provider.setDiagnosticsEnabled(true);
        EditHost host;
        fcitx5::ModernIMEController controller(host, &provider, controllerOptions);
        const auto before = mode == "left-invalidated" ? "这是" : "";
        const auto after = mode == "left-invalidated" || mode == "empty-invalidated" ? "" : "证明";
        type(host, controller, before, after);
        const auto oldPage = controller.page();
        const auto oldRequest = requestAt(oldPage, 0);
        const auto savedDocument = host.document;
        if (mode != "empty-invalidated")
            assertTrue(contextGain(provider, "事实") > 0.0, "learned context actually affects scored candidate");
        else
            assertTrue(contextGain(provider, "事实") == 0.0, "empty context has no learned-context evidence");

        if (mode == "focus-lost") {
            host.exposeContext = false;
            controller.setActive(false);
            assertTrue(controller.page().rawInput.empty() && controller.page().items.empty() &&
                           !controller.select(oldRequest) && host.commits.empty(),
                       "focus loss cancels composition and refuses old display");
            continue;
        }
        if (mode == "right-changed") {
            host.document.after = "方案";
            controller.setContext("", host.document.after);
        } else if (mode == "sensitive") {
            host.exposeContext = false;
            controller.setSensitive(true);
        } else if (mode == "context-disabled" || mode == "learning-disabled") {
            auto copts = controllerOptions;
            if (mode == "context-disabled") copts.contextLearningEnabled = false;
            else copts.learningEnabled = false;
            controller.setOptions(copts);
        } else {
            host.exposeContext = false;
            controller.setContext("", "", mode == "unavailable" ? Availability::Unavailable
                                                                : Availability::Invalidated);
        }

        const auto currentPage = controller.page();
        assertTrue(currentPage.displayGeneration != oldPage.displayGeneration &&
                       !controller.select(oldRequest) && host.commits.empty(),
                   "context event refuses stale display selection");
        assertTrue(currentPage.rawInput == "shishi" && !currentPage.items.empty(),
                   "context event keeps active composition");
        if (mode == "empty-invalidated") {
            assertTrue(currentPage.generation == oldPage.generation,
                       "empty context invalidation needs no provider recompute");
        } else {
            assertTrue(currentPage.generation != oldPage.generation,
                       "nonempty context loss or change must publish a new provider generation");
        }
        const bool changed = mode == "right-changed";
        assertTrue(contextGain(provider, "事实") == 0.0 &&
                       (contextGain(provider, "实施") > 0.0) == changed,
                   "lost surrounding text cannot contribute stale candidate context evidence");
        const auto currentRequest = requestAt(currentPage, 0);
        const auto reference = freshFront(mode != "learning-disabled", mode != "context-disabled",
                                          mode == "sensitive", changed ? "方案" : "");
        assertTrue(currentRequest.expected == reference && currentRequest.expected.consumedInputBytes == 6,
                   "new display selects the same full identity as a fresh matching context");
        if (mode == "invalidated" || mode == "unavailable") {
            assertTrue(controller.select(currentRequest) &&
                           host.commits == std::vector<std::string>{reference.text} &&
                           host.document.before == savedDocument.before + reference.text &&
                           host.document.after == savedDocument.after && controller.page().rawInput.empty() &&
                           provider.flush(),
                       "new display commits recomputed first choice while preserving host right text");
        }
    }
    std::cout << "[PASS] right-only context loss invalidates the provider and preserves confirmed selection\n";
}

void testGeneratedTextLearning(const std::filesystem::path &directory) {
    modernime::pinyin::PinyinDataPaths paths;
    paths.learningStore = directory / "generated.sqlite3";
    {
        modernime::pinyin::PinyinCandidateProvider provider(paths);
        RecordingHost host;
        modernime::fcitx5::ModernIMEController controller(host, &provider);
        for (int repeat = 0; repeat < 3; ++repeat) {
            for (const auto input : {"v123", "rq", "sj", "xq", "gantanhao"}) {
                for (const char c : std::string_view(input))
                    assertTrue(controller.handle({modernime::fcitx5::KeyKind::Character, c, 0}),
                               "generated input key handled");
                const auto &page = controller.page();
                std::size_t index = 0;
                while (index < page.items.size() &&
                       page.items[index].commitRole != modernime::core::CommitCandidateRole::Generated) ++index;
                assertTrue(index < page.items.size(), "generated candidate has its own learning role");
                const auto text = page.items[index].text;
                assertTrue(!provider.remove(index) && !provider.extractCharacter(index, true),
                           "generated text cannot suppress a dictionary word or form an extracted word");
                assertTrue(controller.select(index) && host.commits.back() == text &&
                               controller.page().rawInput.empty(), "generated text commits and consumes input");
                for (const unsigned char c : text) {
                    if ((c & 0xc0) != 0x80)
                        controller.handle({modernime::fcitx5::KeyKind::Backspace, 0, 0});
                }
            }
        }
        controller.reset();
    }
    modernime::core::LearningStore reopened(paths.learningStore);
    assertTrue(reopened.open() && reopened.snapshot()->entries().empty(),
               "generated selections, repeated phrase formation and deletion leave no persisted learning");
    std::cout << "[PASS] generated text commits without learning pollution\n";
}

void testAmbiguousSyllableController(const std::filesystem::path &directory) {
    modernime::pinyin::PinyinDataPaths paths;
    paths.learningStore = directory / "ambiguous.sqlite3";
    {
        modernime::pinyin::PinyinCandidateProvider provider(paths);
        RecordingHost host;
        modernime::fcitx5::ModernIMEController controller(host, &provider);
        for (int repeat = 0; repeat < 5; ++repeat) {
            for (const char c : std::string_view("xian"))
                controller.handle({modernime::fcitx5::KeyKind::Character, c, 0});
            const auto index = indexOf(controller.page(), "西安");
            assertTrue(index < 3 && controller.select(index) && host.commits.back() == "西安" &&
                           controller.page().rawInput.empty(), "ambiguous word commits through controller");
        }
    }
    modernime::pinyin::PinyinCandidateProvider reopened(paths);
    RecordingHost host;
    modernime::fcitx5::ModernIMEController controller(host, &reopened);
    for (const char c : std::string_view("xian"))
        controller.handle({modernime::fcitx5::KeyKind::Character, c, 0});
    assertTrue(controller.page().items.front().text == "西安" &&
                   controller.page().items.front().consumedInputBytes == 4 &&
                   controller.page().preedit == "xi'an", "reopened learned word becomes first with matching preedit");
    assertTrue(controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0}) && host.commits.back() == "西安",
               "space selects the learned first-page word");
}


void testPartialUndoLearning(const std::filesystem::path &directory,
                             std::string_view scenario, std::string_view backend) {
    using namespace modernime;
    using Kind = fcitx5::KeyKind;
    struct EditHost final : fcitx5::EngineHost {
        std::string text;
        bool rejectReplacement = false;
        void publishPage(const core::CandidatePage &) override {}
        void commit(std::string_view word) override { text.append(word); }
        std::optional<fcitx5::TextEditContext> textEditContext() const override {
            std::size_t count = 0;
            for (unsigned char ch : text) if ((ch & 0xc0) != 0x80) ++count;
            return fcitx5::TextEditContext{text, "", count};
        }
        bool replaceSurrounding(std::string_view left, std::string_view right,
                                std::string_view replacement) override {
            if (rejectReplacement || !right.empty() || !text.ends_with(left)) return false;
            text.resize(text.size() - left.size());
            text.append(replacement);
            return true;
        }
    };
    const auto fixture = directory / std::string(backend) / std::string(scenario);
    std::filesystem::create_directories(fixture);
    pinyin::PinyinDataPaths paths;
    paths.learningStore = fixture / (backend == "lmdb" ? "undo-partial.lmdb" : "undo-partial.sqlite3");
    paths.userDictionary = fixture / "absent-user.txt";
    paths.dictionaryPacks = fixture / "absent-packs";
    paths.bundledDictionaryPacks = fixture / "absent-bundled-packs";
    pinyin::PinyinProviderOptions options;
    options.contextLearningEnabled = false;
    fcitx5::ControllerOptions copts;
    copts.contextLearningEnabled = false;
    pinyin::PinyinCandidateProvider provider(paths, options);
    assertTrue(provider.flush(), "initial learning flush");
    EditHost host;
    fcitx5::ModernIMEController controller(host, &provider, copts);
    controller.setContext("", "", fcitx5::ContextAvailability::Valid);
    const auto type = [&](std::string_view raw) {
        for (char ch : raw)
            assertTrue(controller.handle({Kind::Character, ch, 0}), "type full raw");
    };
    const auto choose = [&](std::string_view word) {
        const auto i = indexOf(controller.page(), word);
        assertTrue(i < controller.page().items.size() && controller.select(i),
                   std::string("select exact candidate: ") + std::string(word));
    };
    std::string actual, actualPinyin, phantom, phantomPinyin;
    if (scenario == "undo-first") {
        type("nihaoma");
        choose("你好");
        assertTrue(host.text == "你好" && controller.page().rawInput == "ma", "prefix preserves ma");
        assertTrue(controller.handle({Kind::UndoCommit}), "undo partial selection");
        assertTrue(host.text.empty() && controller.page().rawInput == "nihaoma", "undo restores raw");
        choose("你好吗");
        actual = "你好吗"; actualPinyin = "ni'hao'ma";
        phantom = "你好你好吗"; phantomPinyin = "ni'hao'ni'hao'ma";
    } else if (scenario == "undo-second") {
        type("nihaoma");
        choose("你");
        assertTrue(host.text == "你" && controller.page().rawInput == "haoma", "first prefix preserves haoma");
        choose("好");
        assertTrue(host.text == "你好" && controller.page().rawInput == "ma", "second prefix preserves ma");
        assertTrue(controller.handle({Kind::UndoCommit}), "undo second partial selection");
        assertTrue(host.text == "你" && controller.page().rawInput == "haoma", "undo preserves first commit");
        choose("好吗");
        actual = "你好吗"; actualPinyin = "ni'hao'ma";
        phantom = "你好好吗"; phantomPinyin = "ni'hao'hao'ma";
    } else if (scenario == "undo-corrected") {
        type("haoxiagnwan");
        choose("好像");
        assertTrue(host.text == "好像" && controller.page().rawInput == "wan", "corrected prefix preserves wan");
        assertTrue(controller.handle({Kind::UndoCommit}), "undo corrected partial selection");
        assertTrue(host.text.empty() && controller.page().rawInput == "haoxiagnwan", "undo restores original typo keys");
        choose("好像玩");
        actual = "好像玩"; actualPinyin = "hao'xiang'wan";
        phantom = "好像好像玩"; phantomPinyin = "hao'xiang'hao'xiang'wan";
    } else {
        type("nihaoma");
        choose("你好");
        assertTrue(host.text == "你好" && controller.page().rawInput == "ma", "prefix preserves ma");
        if (scenario == "undo-rejected") {
            host.rejectReplacement = true;
            assertTrue(!controller.handle({Kind::UndoCommit}), "host refused reversal");
            assertTrue(host.text == "你好" && controller.page().rawInput == "ma", "failed reversal retains actual state");
        }
        choose("吗");
        actual = "你好吗"; actualPinyin = "ni'hao'ma";
        phantom = "你好你好吗"; phantomPinyin = "ni'hao'ni'hao'ma";
    }
    assertTrue(host.text == actual && controller.page().rawInput.empty(), "only actual text in document");
    assertTrue(provider.flush(), "flush undo/reselect learning");
    core::LearningStore reopened(paths.learningStore);
    assertTrue(reopened.openReadOnly(), "open isolated learning store");
    auto snap = reopened.snapshot();
    const bool learned = snap && snap->hasPositiveFrequency(actual, actualPinyin);
    const bool forged = snap && snap->hasPositiveFrequency(phantom, phantomPinyin);
    std::cout << backend << "/" << scenario << ": document=" << host.text << " valid=" << learned
              << " phantom=" << forged << std::endl;
    assertTrue(learned, "actual phrase recorded, including earlier non-undone prefixes");
    assertTrue(!forged, "undone partial prefix must not create a nonexistent learned phrase");
}

// A real dictionary generation change must revoke the displayed selection,
// not turn a physical confirmation key into document input. No selection
// path may use the same old index to retry against the newly displayed page.
void testDictionaryReloadSelectionController(const std::filesystem::path &directory) {
    using namespace modernime;
    using fcitx5::KeyKind;
    const std::string raw = "ceshilingyu";
    const std::string oldWord = "测式翎域", newWord = "测式灵域";
    pinyin::PinyinDataPaths paths;
    paths.userDictionary = directory / "hot-reload-user-dictionary.txt";
    paths.learningStore = directory / "hot-reload-learning.sqlite3";
    const auto writeDictionary = [&](const std::string &word) {
        std::ofstream out(paths.userDictionary, std::ios::trunc);
        out << "ce'shi'ling'yu\t" << word << "\t100\n";
        out.close();
        assertTrue(!out.fail(), "synthetic dictionary saved");
    };
    writeDictionary(oldWord);
    pinyin::PinyinProviderOptions options;
    options.learningEnabled = false;
    pinyin::PinyinCandidateProvider provider(paths, options);
    fcitx5::ControllerOptions controllerOptions;
    controllerOptions.learningEnabled = false;
    struct Host final : fcitx5::EngineHost {
        std::vector<core::CandidatePage> pages;
        std::vector<std::string> commits;
        int pairs = 0, steps = 0;
        void publishPage(const core::CandidatePage &page) override { pages.push_back(page); }
        void commit(std::string_view text) override { commits.emplace_back(text); }
        bool insertPair(std::string_view, std::string_view) override { ++pairs; return true; }
        bool stepOverFallback(std::string_view) override { ++steps; return true; }
    } host;
    fcitx5::ModernIMEController controller(host, &provider, controllerOptions);
    std::uint64_t lastDictionaryGeneration = 0;
    const auto reload = [&](const std::string &word) {
        writeDictionary(word);
        auto shared = provider.sharedResources();
        const auto result = pinyin::PinyinCandidateProvider::reloadUserDictionaryDetailed(shared);
        assertTrue(result.changed && result.dictionaryGeneration > lastDictionaryGeneration,
                   "actual shared dictionary generation changed");
        lastDictionaryGeneration = result.dictionaryGeneration;
    };
    const auto requestAt = [&](const core::CandidatePage &page, const std::string &word) {
        const auto i = indexOf(page, word);
        assertTrue(i < page.items.size(), "manual word actually displayed");
        auto request = core::CandidateSelectionRequest{
            page.sessionId, page.displayGeneration, i,
            core::candidateIdentity(page.items[i], page)};
        assertTrue(request.expected.text == word &&
                       request.expected.consumedInputBytes == raw.size() &&
                       request.expected.action == core::SelectionAction::CommitText,
                   "manual word identity consumes the complete composition");
        return request;
    };
    const auto type = [&]() {
        for (const char c : raw)
            assertTrue(controller.handle({KeyKind::Character, c, 0}), "composition input accepted");
        const auto i = indexOf(controller.page(), oldWord);
        assertTrue(i < controller.page().items.size() && i < 9,
                   "old manual word visible on first page");
        if (controller.page().cursor != i) {
            assertTrue(controller.moveCursor(static_cast<std::ptrdiff_t>(i) -
                                             static_cast<std::ptrdiff_t>(controller.page().cursor)),
                       "old manual word focused");
        }
        return controller.page();
    };
    const auto requireRefreshed = [&](const core::CandidatePage &oldPage, std::size_t priorCommits,
                                      int priorPairs, int priorSteps) {
        const auto &now = controller.page();
        assertTrue(now.displayGeneration > oldPage.displayGeneration &&
                       now.generation > oldPage.generation &&
                       now.sessionId == oldPage.sessionId && now.rawInput == oldPage.rawInput &&
                       now.preeditCursor == oldPage.preeditCursor &&
                       indexOf(now, oldWord) == now.items.size() &&
                       indexOf(now, newWord) < now.items.size() &&
                       host.commits.size() == priorCommits && host.pairs == priorPairs &&
                       host.steps == priorSteps,
                   "old identity rejected, same live composition republished without document action");
        const auto fresh = requestAt(now, newWord);
        assertTrue(fresh.expected.fullPinyin == requestAt(oldPage, oldWord).expected.fullPinyin,
                   "fresh candidate retains complete pinyin identity");
        const auto stale = requestAt(oldPage, oldWord);
        const auto freshGeneration = now.displayGeneration;
        assertTrue(!controller.select(stale) && host.commits.size() == priorCommits &&
                       controller.page().displayGeneration == freshGeneration,
                   "old display request remains permanently rejected");
    };
    const auto confirmNew = [&]() {
        const auto i = indexOf(controller.page(), newWord);
        assertTrue(i < 9, "new manual word visible on first page");
        assertTrue(controller.handle({KeyKind::Digit, 0, static_cast<char>('1' + i)}) &&
                       !host.commits.empty() && host.commits.back() == newWord &&
                       controller.page().rawInput.empty(),
                   "next physical confirmation commits only the newly displayed full identity");
    };
    const auto start = [&]() {
        controller.reset();
        reload(oldWord);
        return type();
    };
    assertTrue(!controller.handle({KeyKind::Digit, 0, '7'}) && host.commits.empty(),
               "idle numeric key still reaches application");
    // Negative controls: a real selection rejection without a resource change
    // and a non-selectable display item must not become successful key handling.
    struct RejectingProvider final : core::CandidateProvider {
        core::CandidatePage current;
        int attempted = 0;
        bool append(std::string_view text) override {
            current.rawInput.append(text);
            current.preedit = current.rawInput;
            core::CandidateItem item;
            item.text = "甲";
            item.fullPinyin = "jia";
            current.items = {std::move(item)};
            ++current.generation;
            return true;
        }
        bool eraseLast() override { return false; }
        bool select(std::size_t) override { ++attempted; return false; }
        void reset() override { current.clear(); }
        const core::CandidatePage &page() const override { return current; }
    } rejecting;
    Host rejectedHost;
    fcitx5::ModernIMEController rejectingController(rejectedHost, &rejecting, controllerOptions);
    for (const char c : std::string("jia"))
        assertTrue(rejectingController.handle({KeyKind::Character, c, 0}), "negative-control composition");
    const auto rejectedGeneration = rejectingController.page().displayGeneration;
    assertTrue(!rejectingController.handle({KeyKind::Digit, 0, '1'}) &&
                   !rejectingController.handle({KeyKind::Space, 0, 0}) &&
                   rejectedHost.commits.empty() && rejecting.attempted == 2 &&
                   rejectingController.page().displayGeneration == rejectedGeneration,
               "same-generation provider rejection does not consume confirmation or publish new page");
    rejecting.current.items[0].source = core::CandidateSource::None;
    rejectingController.refreshPage();
    assertTrue(!rejectingController.handle({KeyKind::Digit, 0, '1'}) &&
                   !rejectingController.handle({KeyKind::Space, 0, 0}) &&
                   rejectedHost.commits.empty() && rejecting.attempted == 2,
               "None remains unselectable and cannot trigger a swallowed confirmation");

    // Preserve composition cursor inside the active raw input as well.
    auto before = start();
    assertTrue(controller.handle({KeyKind::MoveCompositionLeft, 0, 0}), "cursor moved inside composition");
    before = controller.page();
    const auto oldDigit = requestAt(before, oldWord).globalIndex;
    reload(newWord);
    assertTrue(controller.page().displayGeneration == before.displayGeneration &&
                   controller.page().items[oldDigit].text == oldWord,
               "controller genuinely retains old visible identity before confirmation");
    assertTrue(controller.handle({KeyKind::Digit, 0, static_cast<char>('1' + oldDigit)}),
               "stale displayed numeric confirmation must not reach application");
    requireRefreshed(before, 0, 0, 0);
    confirmNew();

    before = start(); reload(newWord);
    const auto firstCommitCount = host.commits.size();
    assertTrue(controller.handle({KeyKind::Space, 0, 0}), "stale space is consumed");
    requireRefreshed(before, firstCommitCount, 0, 0);
    confirmNew();

    before = start(); reload(newWord);
    const auto mouseCount = host.commits.size();
    const auto oldRequest = requestAt(before, oldWord);
    auto bad = oldRequest; ++bad.sessionId;
    assertTrue(!controller.select(bad), "foreign session remains rejected");
    bad = oldRequest; --bad.displayGeneration;
    assertTrue(!controller.select(bad), "foreign display remains rejected");
    bad = oldRequest; bad.expected.text = newWord;
    assertTrue(!controller.select(bad) &&
                   controller.page().displayGeneration == before.displayGeneration,
               "wrong identity cannot trigger refresh nor confirmation");
    assertTrue(!controller.select(oldRequest), "stale external selection remains false");
    requireRefreshed(before, mouseCount, 0, 0);
    confirmNew();

    // The punctuation and extraction fallbacks share this confirmation path.
    // A stale rejection must not retry the same key against a replacement page.
    for (const auto event : {fcitx5::KeyEvent{KeyKind::Punctuation, ',', 0},
                             fcitx5::KeyEvent{KeyKind::Punctuation, '(', 0},
                             fcitx5::KeyEvent{KeyKind::CommitFirstCharacter, 0, 0},
                             fcitx5::KeyEvent{KeyKind::CommitLastCharacter, 0, 0}}) {
        before = start(); reload(newWord);
        auto count = host.commits.size();
        assertTrue(controller.handle(event), "stale punctuation/extraction fallback consumed");
        requireRefreshed(before, count, 0, 0);
        confirmNew();
    }

    // The Provider may have already republished a page independently. The
    // index-only extraction API must not select from that new generation.
    before = start(); reload(newWord);
    const auto &independentlyRefreshed = provider.page();
    assertTrue(independentlyRefreshed.generation != before.generation &&
                   controller.page().displayGeneration == before.displayGeneration,
               "provider refreshed independently while controller still displays old index");
    const auto extractionCount = host.commits.size();
    assertTrue(controller.handle({KeyKind::CommitFirstCharacter, 0, 0, false}),
               "stale explicit extraction without punctuation fallback consumed");
    requireRefreshed(before, extractionCount, 0, 0);
    confirmNew();

    // Filtering Enter confirms the displayed candidate, unlike ordinary
    // Enter which preserves raw spelling. A tiny independent index matches
    // the first character of both manual words without reading user data.
    const auto components = directory / "hot-reload-components.tsv";
    const auto strokes = directory / "hot-reload-strokes.txt";
    { std::ofstream out(components); out << "# ModernIME component lookup v1\nce\t测\t1\n"; }
    { std::ofstream out(strokes); out << "1 测\n"; }
    controller.setCandidateFilterIndex(std::make_shared<const core::CandidateFilterIndex>(components, strokes));
    before = start();
    assertTrue(controller.setCandidateFilter("c:ce"), "synthetic component filter active");
    before = controller.page();
    (void)requestAt(before, oldWord);
    reload(newWord);
    const auto filterCount = host.commits.size();
    assertTrue(controller.handle({KeyKind::Enter, 0, 0}), "stale filter Enter consumed");
    requireRefreshed(before, filterCount, 0, 0);
    assertTrue(controller.candidateFiltering(), "filter mode retained during stale refresh");
    const auto filteredIndex = indexOf(controller.page(), newWord);
    if (controller.page().cursor != filteredIndex)
        controller.moveCursor(static_cast<std::ptrdiff_t>(filteredIndex) -
                              static_cast<std::ptrdiff_t>(controller.page().cursor));
    assertTrue(controller.handle({KeyKind::Enter, 0, 0}) &&
                   host.commits.size() == filterCount + 1 && host.commits.back() == newWord,
               "next real filter Enter confirms new displayed identity");

    // A pending pair close is a distinct fallback: the stale key cannot close
    // the pair or commit new text, but a later genuine close may do both.
    controller.reset();
    assertTrue(controller.handle({KeyKind::Punctuation, '(', 0}) && host.pairs == 1,
               "ordinary opening pair inserted");
    reload(oldWord); before = type(); reload(newWord);
    auto count = host.commits.size();
    assertTrue(controller.handle({KeyKind::Punctuation, ')', 0}), "stale closing pair key consumed");
    requireRefreshed(before, count, 1, 0);
    const auto newIndex = indexOf(controller.page(), newWord);
    if (controller.page().cursor != newIndex)
        controller.moveCursor(static_cast<std::ptrdiff_t>(newIndex) -
                              static_cast<std::ptrdiff_t>(controller.page().cursor));
    assertTrue(controller.handle({KeyKind::Punctuation, ')', 0}) &&
                   host.commits.size() == count + 1 && host.commits.back() == newWord &&
                   host.pairs == 1 && host.steps == 1,
               "next actual closing key commits new candidate once and closes existing pair");

    // These are intentionally not candidate-confirmation keys.
    before = start(); reload(newWord); count = host.commits.size();
    assertTrue(!controller.handle({KeyKind::Digit, 0, '0'}) &&
                   host.commits.size() == count + 1 && host.commits.back() == raw,
               "zero remains raw-input confirmation followed by ordinary numeric key");
    controllerOptions.numberSelection = false;
    controller.setOptions(controllerOptions);
    before = start(); reload(newWord); count = host.commits.size();
    assertTrue(!controller.handle({KeyKind::Digit, 0, '7'}) &&
                   host.commits.size() == count + 1 && host.commits.back() == raw,
               "disabled numeric selection retains raw-input and numeric pass-through");
    before = start(); reload(newWord); count = host.commits.size();
    assertTrue(controller.handle({KeyKind::Enter, 0, 0}) &&
                   host.commits.size() == count + 1 && host.commits.back() == raw,
               "ordinary Enter still commits the original raw pinyin");

    // Ctrl/Shift+Delete share this real forgetting route. Only an eligible
    // stale candidate confirmation is consumed; it cannot delete replacement.
    controllerOptions.learningEnabled = true;
    controllerOptions.numberSelection = true;
    controller.setOptions(controllerOptions);
    assertTrue(provider.flush(), "learning state ready for explicit candidate removal");
    before = start(); reload(newWord);
    (void)provider.page();  // independently refreshed generation, still old controller display
    count = host.commits.size();
    assertTrue(controller.handle({KeyKind::DeleteCandidate, 0, 0}),
               "stale candidate delete not forwarded to document");
    requireRefreshed(before, count, 1, 1);
    const auto currentIndex = indexOf(controller.page(), newWord);
    if (controller.page().cursor != currentIndex)
        controller.moveCursor(static_cast<std::ptrdiff_t>(currentIndex) -
                              static_cast<std::ptrdiff_t>(controller.page().cursor));
    assertTrue(controller.handle({KeyKind::DeleteCandidate, 0, 0}) &&
                   host.commits.size() == count &&
                   indexOf(controller.page(), newWord) == controller.page().items.size(),
               "later explicit deletion removes only the currently displayed manual candidate");
    std::ifstream dictionaryFile(paths.userDictionary);
    const std::string persisted((std::istreambuf_iterator<char>(dictionaryFile)), {});
    assertTrue(persisted.find(newWord) == std::string::npos,
               "legitimate fresh forget persisted; stale attempt did not delete replacement");
    controller.reset();
    assertTrue(!controller.handle({KeyKind::DeleteCandidate, 0, 0}),
               "idle candidate delete remains ordinary document shortcut");
    before = start(); reload(newWord);
    controller.setSensitive(true);
    const auto sensitivePage = controller.page();
    assertTrue(!controller.handle({KeyKind::DeleteCandidate, 0, 0}) &&
                   controller.page().displayGeneration == sensitivePage.displayGeneration,
               "sensitive candidate cannot mutate or consume deletion");
    controller.setSensitive(false);
    controllerOptions.learningEnabled = false;
    controller.setOptions(controllerOptions);
    before = start(); reload(newWord);
    assertTrue(!controller.handle({KeyKind::DeleteCandidate, 0, 0}),
               "learning-disabled delete retains old refusal behavior");
}

int main(int argc, char **argv) {

    // 先构造目录，最后清理；所有Provider/Writer须先完成析构。
    TempDirectory tempDirectory;
    if (argc == 2 && std::string_view(argv[1]) == "--dictionary-reload-selection") {
        testDictionaryReloadSelectionController(tempDirectory.path());
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--right-context-invalidation") {
        testRightContextInvalidationController(tempDirectory.path());
        return 0;
    }
    const std::vector<std::string_view> partialUndoCases{
        "undo-first", "undo-second", "undo-corrected", "undo-rejected", "ordinary-partial"};
    if (argc >= 2 && std::string_view(argv[1]) == "--partial-undo") {
        if (argc == 2) {
            for (const auto scenario : partialUndoCases)
                for (const std::string_view backend : {"sqlite", "lmdb"})
                    testPartialUndoLearning(tempDirectory.path(), scenario, backend);
            return 0;
        }
        for (const auto scenario : partialUndoCases) {
            if (argc == 3 && std::string_view(argv[2]) == scenario) {
                for (const std::string_view backend : {"sqlite", "lmdb"})
                    testPartialUndoLearning(tempDirectory.path(), scenario, backend);
                return 0;
            }
        }
        assertTrue(false, "unknown partial-undo scenario");
    }
    testDictionaryReloadSelectionController(tempDirectory.path());
    testAmbiguousSyllableController(tempDirectory.path());
    testGeneratedTextLearning(tempDirectory.path());
    if (argc == 2 && std::string_view(argv[1]) == "--generated-text") return 0;
    testLearnedSentenceController(tempDirectory.path());
    testKnownWordSentenceController(tempDirectory.path());
    if (argc == 2 && std::string_view(argv[1]) == "--learned-sentence") return 0;
    testContextModelController(tempDirectory.path());
    if (argc == 2 && std::string_view(argv[1]) == "--context-model") return 0;
    testRightContextInvalidationController(tempDirectory.path());
    testColdPagingController(tempDirectory.path());
    if (argc == 2 && std::string_view(argv[1]) == "--cold-recall") return 0;
    testShuangpinController(tempDirectory.path());
    if (argc == 2 && std::string_view(argv[1]) == "--shuangpin") return 0;
    for (const auto scenario : partialUndoCases)
        for (const std::string_view backend : {"sqlite", "lmdb"})
            testPartialUndoLearning(tempDirectory.path(), scenario, backend);
    std::cout << "Test directory: " << tempDirectory.path() << std::endl;
    const auto mainLearningDbPath = tempDirectory.path() / "integration_main_learn.sqlite3";
    modernime::pinyin::PinyinDataPaths mainPaths;
    mainPaths.learningStore = mainLearningDbPath;
    modernime::pinyin::PinyinCandidateProvider provider(mainPaths);
    RecordingHost host;
    modernime::fcitx5::ModernIMEController controller(host, &provider);

    for (int iteration = 0; iteration < 100; ++iteration) {
        for (const char character : std::string_view("nihao")) {
            assertTrue(controller.handle({
                           modernime::fcitx5::KeyKind::Character, character, 0}),
                       "pinyin character is handled");
        }
        assertTrue(controller.page().preedit == "ni'hao",
                   "controller exposes segmented LibIME preedit");
        assertTrue(!controller.page().items.empty(),
                   "controller exposes LibIME candidates");
        assertTrue(controller.page().items.front().text == "你好",
                   "controller exposes ranked top candidate");
        assertTrue(controller.handle(
                       {modernime::fcitx5::KeyKind::Space, 0, 0}),
                   "space commits the top LibIME candidate");
        assertTrue(host.commits.back() == "你好",
                   "top LibIME candidate is committed");
        assertTrue(controller.page().preedit.empty(),
                   "commit clears the controller page");
    }

    for (const char character : std::string_view("nihao")) {
        assertTrue(controller.handle(
                       {modernime::fcitx5::KeyKind::Character, character, 0}),
                   "editable pinyin input is accepted");
    }
    assertTrue(controller.handle(
                   {modernime::fcitx5::KeyKind::MoveCompositionLeft, 0, 0}) &&
                   controller.handle(
                       {modernime::fcitx5::KeyKind::MoveCompositionLeft, 0, 0}),
               "composition cursor moves inside segmented pinyin");
    assertTrue(controller.page().preedit == "ni'hao" &&
                   controller.page().preeditCursor == 4,
               "raw cursor maps across an automatically inserted separator");
    assertTrue(controller.handle(
                   {modernime::fcitx5::KeyKind::Character, 'n', 0}),
               "LibIME composition accepts insertion in the middle");
    assertTrue(controller.handle(
                   {modernime::fcitx5::KeyKind::Backspace, 0, 0}) &&
                   controller.page().preedit == "ni'hao" &&
                   controller.page().items.front().text == "你好",
               "middle backspace restores candidates without retyping the phrase");

    assertTrue(controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0}),
               "edited composition is committed before the partial test");
    for (const char character : std::string_view("nihaoalaodi")) {
        assertTrue(controller.handle(
                       {modernime::fcitx5::KeyKind::Character, character, 0}),
                   "long pinyin input is accepted");
    }
    const auto phraseIndex = indexOf(controller.page(), "你好啊");
    assertTrue(phraseIndex < controller.page().items.size(),
               "controller exposes the phrase-prefix candidate");
    assertTrue(controller.select(phraseIndex),
               "controller selects the phrase-prefix candidate");
    assertTrue(host.commits.back() == "你好啊",
               "partial selection commits only the selected phrase");
    assertTrue(controller.page().rawInput == "laodi" &&
                   controller.page().preedit == "lao'di",
               "controller keeps the remaining pinyin active");
    // Commit the remaining "laodi" from previous test
    assertTrue(controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0}),
               "commit remaining partial pinyin");
    assertTrue(controller.page().preedit.empty(), "controller is clear");

    // Test English words: fact, good, apple, test commit directly with space
    for (const char* word : {"fact", "good", "apple", "test", "date"}) {
        for (const char character : std::string_view(word)) {
            assertTrue(controller.handle({
                           modernime::fcitx5::KeyKind::Character, character, 0}),
                       "character is handled");
        }
        if (controller.page().items.empty() || controller.page().items.front().text != word) {
            std::cerr << "FAILED on word: " << word << ", actual top: " 
                      << (controller.page().items.empty() ? "EMPTY" : controller.page().items.front().text) 
                      << " (source: " << (controller.page().items.empty() ? -1 : (int)controller.page().items.front().source) << ")" << std::endl;
        }
        assertTrue(!controller.page().items.empty() &&
                       controller.page().items.front().text == word,
                   "English word is the top candidate");
        assertTrue(controller.page().preedit == word,
                   "English preedit has no apostrophe segmentation");
        assertTrue(controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0}),
                   "space commits the English word");
        assertTrue(host.commits.back() == word,
                   "the English word is committed");
    }

    // Test trusted abbreviation: bj commits 北京
    for (const char character : std::string_view("bj")) {
        assertTrue(controller.handle({
                       modernime::fcitx5::KeyKind::Character, character, 0}),
                   "bj character is handled");
    }
    assertTrue(!controller.page().items.empty() &&
                   controller.page().items.front().text == "北京",
               "bj top candidate is 北京");
    assertTrue(controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0}),
               "space commits 北京");
    assertTrue(host.commits.back() == "北京",
               "北京 is committed");

    // Test English prefix prediction: gara commits garage with Space
    for (const char character : std::string_view("gara")) {
        assertTrue(controller.handle({
                       modernime::fcitx5::KeyKind::Character, character, 0}),
                   "gara character is handled");
    }
    assertTrue(!controller.page().items.empty() &&
                   controller.page().items.front().text == "garage",
               "gara top candidate is garage");
    assertTrue(controller.page().items.size() > 1 &&
                   controller.page().items[1].text == "gara",
               "gara second candidate is raw gara");
    assertTrue(controller.page().preedit == "gara",
               "gara preedit has no apostrophes");
    assertTrue(controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0}),
               "space commits garage");
    assertTrue(host.commits.back() == "garage",
               "garage is committed");

    // Test English prefix raw selection: gara with 2 commits raw gara
    for (const char character : std::string_view("gara")) {
        assertTrue(controller.handle({
                       modernime::fcitx5::KeyKind::Character, character, 0}),
                   "gara character is handled");
    }
    assertTrue(controller.handle({modernime::fcitx5::KeyKind::Digit, 0, '2'}),
               "digit 2 selects raw gara");
    assertTrue(host.commits.back() == "gara",
               "raw gara is committed");

    // Test English prefix prediction: appl commits apple with Space
    for (const char character : std::string_view("appl")) {
        assertTrue(controller.handle({
                       modernime::fcitx5::KeyKind::Character, character, 0}),
                   "appl character is handled");
    }
    assertTrue(!controller.page().items.empty() &&
                   controller.page().items.front().text == "apple",
               "appl top candidate is apple");
    assertTrue(controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0}),
               "space commits apple");
    assertTrue(host.commits.back() == "apple",
               "apple is committed");


    // Test Up/Down key page flipping in normal candidate mode
    for (const char character : std::string_view("hao")) {
        assertTrue(controller.handle({
                       modernime::fcitx5::KeyKind::Character, character, 0}),
                   "hao character is handled");
    }
    assertTrue(!controller.page().items.empty(), "hao has candidates");
    const auto initialCursor = controller.page().cursor;
    assertTrue(initialCursor == 0, "initial cursor is at 0");
    assertTrue(controller.page().pageBoundaries.size() > 1,
               "hao has multiple candidate pages");
    assertTrue(controller.handle(
                   {modernime::fcitx5::KeyKind::NextClipboardItem, 0, 0}),
               "Down key moves to next candidate page");
    assertTrue(controller.page().cursor == controller.page().pageBoundaries[1].begin,
               "cursor advanced to next page boundary");
    assertTrue(controller.handle(
                   {modernime::fcitx5::KeyKind::PreviousClipboardItem, 0, 0}),
               "Up key moves back to previous candidate page");
    assertTrue(controller.page().cursor == 0,
               "cursor returned to first page boundary");
    assertTrue(controller.handle({modernime::fcitx5::KeyKind::Space, 0, 0}),
               "space commits top candidate");


    // Test repeated selection habit: selecting deep candidate elevates it to rank 0
    const auto repeatLearningDbPath = tempDirectory.path() / "integration_repeat_learn.sqlite3";

    // Test dual-attribute word like adaptive elevation in controller
    const auto dualLearningDbPath = tempDirectory.path() / "integration_dual_learn.sqlite3";
    {
        modernime::pinyin::PinyinDataPaths dualPaths;
        dualPaths.learningStore = dualLearningDbPath;
        modernime::pinyin::PinyinCandidateProvider dualProvider(dualPaths);
        RecordingHost dualHost;
        modernime::fcitx5::ModernIMEController dualController(dualHost, &dualProvider);

        // Initially typing like: candidate 0 is 立刻, candidate 1 is like
        for (char c : std::string_view("like")) {
            dualController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!dualController.page().items.empty() &&
                   dualController.page().items.front().text == "立刻",
                   "initially like defaults to 立刻");
        const auto likeIdx = indexOf(dualController.page(), "like");
        assertTrue(likeIdx == 1, "like is candidate 1");
        
        // Select candidate 1 (English like)
        dualController.select(1);
        assertTrue(dualHost.commits.back() == "like", "like is committed by select(1)");

        // Re-type like: 常用高频词汇（如 立刻、那么）坚守中文优先原则，中文词语仍稳居首位（rank 0）
        for (char c : std::string_view("like")) {
            dualController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!dualController.page().items.empty() &&
                   dualController.page().items.front().text == "立刻",
                   "high-frequency Chinese word 立刻 remains at rank 0 after selecting like");
        assertTrue(indexOf(dualController.page(), "like") == 1,
                   "like remains candidate 1");
        assertTrue(dualController.handle({modernime::fcitx5::KeyKind::Space, 0, 0}),
                   "space commits 立刻");
        assertTrue(dualHost.commits.back() == "立刻", "立刻 is committed directly by space");

        // 验证 name -> 那么：无论是否偶选过英文 name，输入 name 空格上屏依旧是“那么”
        for (char c : std::string_view("name")) {
            dualController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!dualController.page().items.empty() &&
                   dualController.page().items.front().text == "那么",
                   "initially name defaults to 那么");
        const auto nameIdx = indexOf(dualController.page(), "name");
        assertTrue(nameIdx == 1, "name is candidate 1");
        dualController.select(1); // 偶选英文 name
        assertTrue(dualHost.commits.back() == "name", "name is committed by select(1)");

        // 再次输入 name：常用高频词汇 那么 仍稳居首位，空格直接上屏 那么
        for (char c : std::string_view("name")) {
            dualController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!dualController.page().items.empty() &&
                   dualController.page().items.front().text == "那么",
                   "high-frequency Chinese word 那么 remains at rank 0 after selecting name");
        assertTrue(dualController.handle({modernime::fcitx5::KeyKind::Space, 0, 0}),
                   "space commits 那么");
        assertTrue(dualHost.commits.back() == "那么", "那么 is committed directly by space");
    }

    {
        modernime::pinyin::PinyinDataPaths repeatPaths;
        repeatPaths.learningStore = repeatLearningDbPath;
        modernime::pinyin::PinyinCandidateProvider repeatProvider(repeatPaths);
        RecordingHost repeatHost;
        modernime::fcitx5::ModernIMEController repeatController(repeatHost, &repeatProvider);

        // Initially type zd: '中断' is around index 53
        for (char c : std::string_view("zd")) {
            repeatController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        std::size_t initialZhongduanIdx = indexOf(repeatController.page(), "中断");
        assertTrue(initialZhongduanIdx > 10, "initially 中断 is not on first two pages");

        // Repeat select 中断 10 times
        for (int cycle = 0; cycle < 10; ++cycle) {
            std::size_t idx = indexOf(repeatController.page(), "中断");
            if (idx < repeatController.page().items.size()) {
                repeatController.select(idx);
            }
            for (char c : std::string_view("zd")) {
                repeatController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
            }
        }
        assertTrue(!repeatController.page().items.empty() &&
                   repeatController.page().items.front().text == "中断",
                   "after 10 selections, 中断 is elevated to top candidate (rank 0)");
        assertTrue(repeatController.handle({modernime::fcitx5::KeyKind::Space, 0, 0}),
                   "space commits 中断");
        assertTrue(repeatHost.commits.back() == "中断",
                   "中断 is committed directly by space");
    }

    // Test typo transposition yuedign -> 约定 space commit
    {
        modernime::pinyin::PinyinDataPaths typoPaths;
        modernime::pinyin::PinyinCandidateProvider typoProvider(typoPaths);
        RecordingHost typoHost;
        modernime::fcitx5::ModernIMEController typoController(typoHost, &typoProvider);

        for (char c : std::string_view("yuedign")) {
            typoController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!typoController.page().items.empty(), "yuedign has candidates in engine");
        assertTrue(typoController.page().items.front().text == "约定",
                   "yuedign typo candidate ranks 约定 at rank 0");
        assertTrue(typoController.handle({modernime::fcitx5::KeyKind::Space, 0, 0}),
                   "space commits 约定");
        assertTrue(typoHost.commits.back() == "约定",
                   "yuedign committed 约定 directly by space");
    }

    
    // Settings clears in WAL must reset ranking in shared, already-active providers.
    {
        const auto path = tempDirectory.path() /
                          "modernime-ranking-wal-clear.sqlite3";
        modernime::pinyin::PinyinDataPaths paths;
        paths.learningStore = path;
        auto shared = modernime::pinyin::PinyinCandidateProvider::createSharedResources(paths, {});
        modernime::pinyin::PinyinCandidateProvider active(shared);
        for (int cycle = 0; cycle < 10; ++cycle) {
            active.append("zd");
            const auto index = indexOf(active.page(), "中断");
            assertTrue(index < active.page().items.size() && active.select(index),
                       "active provider records repeated deep-candidate selections");
        }
        assertTrue(modernime::pinyin::PinyinCandidateProvider::reloadLearningStore(shared),
                   "learning is durable before the settings clear");
        active.append("zd");
        assertTrue(active.page().items.front().text == "中断",
                   "learned ranking is visible before external clear");
        active.reset();
        modernime::core::LearningStore settings(path);
        assertTrue(settings.open(), "settings opens the active engine database");
        const auto before = std::filesystem::last_write_time(path);
        assertTrue(settings.clear() && std::filesystem::last_write_time(path) == before,
                   "real settings clear stays in WAL while engine connection is open");
        assertTrue(modernime::pinyin::PinyinCandidateProvider::refreshLearningStore(shared),
                   "engine polling API observes the external WAL reset");
        active.append("zd");
        assertTrue(indexOf(active.page(), "中断") > 10,
                   "an existing provider no longer ranks the cleared learned candidate first");
        assertTrue(!modernime::pinyin::PinyinCandidateProvider::refreshLearningStore(shared),
                   "unchanged learning does not trigger another reload");
        assertTrue(settings.clear(), "settings clears again before the next timer tick");
        const auto selected = indexOf(active.page(), "中断");
        assertTrue(selected < active.page().items.size() && active.select(selected),
                   "active provider accepts its first new selection before polling");
        assertTrue(modernime::pinyin::PinyinCandidateProvider::reloadLearningStore(shared),
                   "first post-clear selection is flushed through the real provider");
        const auto postClear = settings.snapshot();
        assertTrue(postClear->entries().size() == 1 &&
                       postClear->entries().front().phrase == "中断" &&
                       postClear->entries().front().frequency == 1,
                   "first post-clear provider selection persists without old learned frequency");
        settings.close();
        active.reset();
    }

    // Stress test: rapid typing and short/incomplete syllables
    {
        modernime::pinyin::PinyinDataPaths stressPaths;
        modernime::pinyin::PinyinCandidateProvider stressProvider(stressPaths);
        RecordingHost stressHost;
        modernime::fcitx5::ModernIMEController stressController(stressHost, &stressProvider);

        for (char c1 = 'a'; c1 <= 'z'; ++c1) {
            stressController.handle({modernime::fcitx5::KeyKind::Character, c1, 0});
            stressController.handle({modernime::fcitx5::KeyKind::Escape, 0, 0});
        }

        for (char c1 = 'a'; c1 <= 'f'; ++c1) {
            for (char c2 = 'a'; c2 <= 'f'; ++c2) {
                stressController.handle({modernime::fcitx5::KeyKind::Character, c1, 0});
                stressController.handle({modernime::fcitx5::KeyKind::Character, c2, 0});
                stressController.handle({modernime::fcitx5::KeyKind::Escape, 0, 0});
            }
        }
    }

    // Test context association in controller without SurroundingText:
    {
        modernime::pinyin::PinyinDataPaths ctxPaths;
        const auto ctxLearningPath = tempDirectory.path() / "modernime-engine-ctx.sqlite3";
        ctxPaths.learningStore = ctxLearningPath.string();
        modernime::pinyin::PinyinProviderOptions ctxOptions;
        ctxOptions.learningEnabled = true;
        ctxOptions.contextLearningEnabled = true;
        modernime::pinyin::PinyinCandidateProvider ctxProvider(ctxPaths, ctxOptions);
        RecordingHost ctxHost;
        modernime::fcitx5::ModernIMEController ctxController(ctxHost, &ctxProvider);

        // Train: commit 王 (no surrounding text, setContext("", "") called)
        ctxController.setContext(
            "", "", modernime::fcitx5::ContextAvailability::Unavailable);
        for (char c : std::string_view("wang")) {
            ctxController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        ctxController.select(indexOf(ctxController.page(), "王"));

        // Train: commit 绍
        ctxController.setContext(
            "", "", modernime::fcitx5::ContextAvailability::Unavailable);
        for (char c : std::string_view("shao")) {
            ctxController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        ctxController.select(indexOf(ctxController.page(), "绍"));

        // Train: commit 龙
        ctxController.setContext(
            "", "", modernime::fcitx5::ContextAvailability::Unavailable);
        for (char c : std::string_view("long")) {
            ctxController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        ctxController.select(indexOf(ctxController.page(), "龙"));

        ctxProvider.flush();

        // Now test sequence: reset and start fresh
        ctxController.reset();

        // 1. Commit 王
        ctxController.setContext(
            "", "", modernime::fcitx5::ContextAvailability::Unavailable);
        for (char c : std::string_view("wang")) {
            ctxController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        ctxController.select(indexOf(ctxController.page(), "王"));

        // 2. Type shao without surrounding text:
        ctxController.setContext(
            "", "", modernime::fcitx5::ContextAvailability::Unavailable);
        for (char c : std::string_view("shao")) {
            ctxController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!ctxController.page().items.empty() &&
                   ctxController.page().items.front().text == "绍",
                   "controller maintains fallback context '王' and boosts 绍 to rank 0");
        ctxController.select(0);

        // 3. Type long without surrounding text:
        ctxController.setContext(
            "", "", modernime::fcitx5::ContextAvailability::Unavailable);
        for (char c : std::string_view("long")) {
            ctxController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!ctxController.page().items.empty() &&
                   ctxController.page().items.front().text == "龙",
                   "controller maintains fallback context '王绍' and boosts 龙 to rank 0");
        ctxController.select(0);

        // 4. Punctuation resets fallback context:
        ctxController.handle({modernime::fcitx5::KeyKind::Punctuation, ',', 0});
        ctxController.setContext(
            "", "", modernime::fcitx5::ContextAvailability::Unavailable);
        for (char c : std::string_view("shao")) {
            ctxController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!ctxController.page().items.empty() &&
                   ctxController.page().items.front().text != "绍",
                   "punctuation resets fallback context so 绍 is not rank 0");
        ctxController.reset();
    }

    // Test custom English term learning via Enter and prefix completion:
    {
        modernime::pinyin::PinyinDataPaths engPaths;
        const auto engLearningPath = tempDirectory.path() / "modernime-engine-eng.sqlite3";
        engPaths.learningStore = engLearningPath.string();
        modernime::pinyin::PinyinProviderOptions engOptions;
        engOptions.learningEnabled = true;
        modernime::pinyin::PinyinCandidateProvider engProvider(engPaths, engOptions);
        RecordingHost engHost;
        modernime::fcitx5::ModernIMEController engController(engHost, &engProvider);

        // Commit gnueabihf 5 times via Enter
        for (int i = 0; i < 5; ++i) {
            for (char c : std::string_view("gnueabihf")) {
                engController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
            }
            assertTrue(engController.handle({modernime::fcitx5::KeyKind::Enter, 0, 0}),
                       "Enter commits raw gnueabihf");
            assertTrue(engHost.commits.back() == "gnueabihf", "host committed gnueabihf");
        }
        engProvider.flush();

        // 1. gnu -> top candidate is gnueabihf, space commits it
        for (char c : std::string_view("gnu")) {
            engController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!engController.page().items.empty() &&
                   engController.page().items.front().text == "gnueabihf",
                   "gnu predicts gnueabihf at rank 0");
        assertTrue(engController.handle({modernime::fcitx5::KeyKind::Space, 0, 0}),
                   "Space commits gnueabihf");
        assertTrue(engHost.commits.back() == "gnueabihf", "host committed gnueabihf via Space");

        // 2. gnue -> top candidate is gnueabihf
        for (char c : std::string_view("gnue")) {
            engController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!engController.page().items.empty() &&
                   engController.page().items.front().text == "gnueabihf",
                   "gnue predicts gnueabihf at rank 0");
        engController.handle({modernime::fcitx5::KeyKind::Escape, 0, 0});

        // 3. gnuea -> top candidate is gnueabihf
        for (char c : std::string_view("gnuea")) {
            engController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!engController.page().items.empty() &&
                   engController.page().items.front().text == "gnueabihf",
                   "gnuea predicts gnueabihf at rank 0");
        engController.handle({modernime::fcitx5::KeyKind::Escape, 0, 0});

        // 4. Escape cancels without learning:
        for (char c : std::string_view("notlearned")) {
            engController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        engController.handle({modernime::fcitx5::KeyKind::Escape, 0, 0});
        engProvider.flush();

        for (char c : std::string_view("notle")) {
            engController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(indexOf(engController.page(), "notlearned") == engController.page().items.size(),
                   "cancelled term is not learned");
        engController.handle({modernime::fcitx5::KeyKind::Escape, 0, 0});
    }

    // 显式取首/末字及标点回退集成测试
    {
        const auto extractLearningPath =
            tempDirectory.path() / "modernime-engine-extract.sqlite3";

        modernime::pinyin::PinyinDataPaths extractPaths;
        extractPaths.learningStore = extractLearningPath.string();
        modernime::pinyin::PinyinCandidateProvider extractProvider(extractPaths);
        RecordingHost extractHost;
        modernime::fcitx5::ModernIMEController extractController(
            extractHost, &extractProvider);

        // 1. 输入 jianpan -> 首选 键盘
        for (char c : std::string_view("jianpan")) {
            extractController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!extractController.page().items.empty() &&
                   extractController.page().items.front().text == "键盘",
                   "jianpan produces 键盘 as top candidate");

        // 2. 按 [ (CommitFirstCharacter) 取首字
        assertTrue(extractController.handle(
                       {modernime::fcitx5::KeyKind::CommitFirstCharacter, '[', 0}),
                   "[ key extracts first character");
        assertTrue(extractHost.commits.back() == "键", "committed first character 键");
        assertTrue(extractController.page().preedit.empty(), "preedit cleared");
        extractProvider.flush();

        // 3. 验证温和提升：单次取字即被标记为 Learned 并获得学习加分
        for (char c : std::string_view("jian")) {
            extractController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        const auto singleExtractIdx = indexOf(extractController.page(), "键");
        assertTrue(singleExtractIdx < extractController.page().items.size(),
                   "found 键 in candidates after single extraction");
        assertTrue(extractController.page().items[singleExtractIdx].source ==
                       modernime::core::CandidateSource::Learned,
                   "键 is classified as Learned after single extraction");
        extractController.handle({modernime::fcitx5::KeyKind::Escape, 0, 0});

        // 多次明确取字（累计 5 次）：逐步晋升至首位
        for (int rep = 0; rep < 4; ++rep) {
            for (char c : std::string_view("jianpan")) {
                extractController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
            }
            extractController.handle(
                {modernime::fcitx5::KeyKind::CommitFirstCharacter, '[', 0});
        }
        extractProvider.flush();

        for (char c : std::string_view("jian")) {
            extractController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!extractController.page().items.empty() &&
                   extractController.page().items.front().text == "键",
                   "键 is promoted to top candidate after repeated extractions");
        extractController.handle({modernime::fcitx5::KeyKind::Escape, 0, 0});

        // 4. 输入 jianpan，按 ] (CommitLastCharacter) 取末字
        for (int rep = 0; rep < 5; ++rep) {
            for (char c : std::string_view("jianpan")) {
                extractController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
            }
            assertTrue(extractController.handle(
                           {modernime::fcitx5::KeyKind::CommitLastCharacter, ']', 0}),
                       "] key extracts last character");
            assertTrue(extractHost.commits.back() == "盘", "committed last character 盘");
            assertTrue(extractController.page().preedit.empty(), "preedit cleared");
        }
        extractProvider.flush();

        // 5. 验证学习：输入 pan，多次取字后 盘 晋升至首位
        for (char c : std::string_view("pan")) {
            extractController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!extractController.page().items.empty() &&
                   extractController.page().items.front().text == "盘",
                   "盘 is promoted to top candidate for pan after extraction learning");
        extractController.handle({modernime::fcitx5::KeyKind::Escape, 0, 0});

        // 6. 空闲状态下按 [ 和 ]：回退至中文标点 【 和 】
        assertTrue(extractController.handle(
                       {modernime::fcitx5::KeyKind::CommitFirstCharacter, '[', 0}),
                   "[ commits Chinese punctuation when idle");
        assertTrue(extractHost.commits.back() == "【", "committed Chinese punctuation 【");

        assertTrue(extractController.handle(
                       {modernime::fcitx5::KeyKind::CommitLastCharacter, ']', 0}),
                   "] commits Chinese punctuation when idle");
        assertTrue(extractHost.commits.back() == "】", "committed Chinese punctuation 】");
    }

    // -------------------------------------------------------------------------
    // Task 9 (P2): 经真实周边文本确认的后续删除反馈（键盘删除盘后学键）
    // -------------------------------------------------------------------------
    {
        const auto delLearningPath =
            tempDirectory.path() / "modernime-engine-del-feedback.sqlite3";

        modernime::pinyin::PinyinDataPaths delPaths;
        delPaths.learningStore = delLearningPath.string();
        modernime::pinyin::PinyinCandidateProvider delProvider(delPaths);
        RecordingHost delHost;
        modernime::fcitx5::ModernIMEController delController(
            delHost, &delProvider);

        // 1. 设置周边上下文 "使用"，输入 jianpan，选择候选 "键盘"
        delController.setContext("使用", "");
        for (char c : std::string_view("jianpan")) {
            delController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        const auto jianpanIdx = indexOf(delController.page(), "键盘");
        assertTrue(jianpanIdx < delController.page().items.size(),
                   "found 键盘 in candidates");
        assertTrue(delController.select(jianpanIdx), "selected 键盘");
        assertTrue(delHost.commits.back() == "键盘", "committed 键盘");
        assertTrue(delController.page().preedit.empty(), "composition empty after commit");

        // 2. 空闲状态按 Backspace：控制器放行给宿主应用
        assertTrue(!delController.handle(
                       {modernime::fcitx5::KeyKind::Backspace, 0, 0}),
                   "Backspace when idle passes through to client application");

        // 3. 宿主应用删除末字 "盘"，周边文本从 "使用键盘" 更新为 "使用键"
        delController.setContext("使用键", "");
        delProvider.flush();

        // 4. 验证单次删除反馈学习：输入 jian，"键" 已被标记为 Learned
        for (char c : std::string_view("jian")) {
            delController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        const auto learnedJianIdx = indexOf(delController.page(), "键");
        assertTrue(learnedJianIdx < delController.page().items.size(),
                   "found 键 in candidates after deletion feedback");
        assertTrue(delController.page().items[learnedJianIdx].source ==
                       modernime::core::CandidateSource::Learned,
                   "键 is Learned after deletion feedback");
        delController.handle({modernime::fcitx5::KeyKind::Escape, 0, 0});

        // 5. 多次重复组词删除反馈（累计 5 次）：逐步将 "键" 晋升至首位
        for (int rep = 0; rep < 4; ++rep) {
            delController.setContext("使用", "");
            for (char c : std::string_view("jianpan")) {
                delController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
            }
            const auto idx = indexOf(delController.page(), "键盘");
            delController.select(idx);
            delController.handle({modernime::fcitx5::KeyKind::Backspace, 0, 0});
            delController.setContext("使用键", "");
        }
        delProvider.flush();

        delController.setContext("使用", "");
        for (char c : std::string_view("jian")) {
            delController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!delController.page().items.empty() &&
                   delController.page().items.front().text == "键",
                   "键 is promoted to top candidate after repeated deletion feedback");
        delController.handle({modernime::fcitx5::KeyKind::Escape, 0, 0});

        // 6. 反例验证 1：删除整词（"使用键盘" -> "使用"）不误学字
        delController.setContext("使用", "");
        for (char c : std::string_view("ceshi")) {
            delController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        delController.select(0); // 提交 "测试"
        delController.handle({modernime::fcitx5::KeyKind::Backspace, 0, 0});
        // 模拟全选删除整词：前后文本恢复为 "使用"
        delController.setContext("使用", "");
        delProvider.flush();
        // 验证没有误学单字 "测"
        for (char c : std::string_view("ce")) {
            delController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        const auto ceIdx = indexOf(delController.page(), "测");
        if (ceIdx < delController.page().items.size()) {
            assertTrue(delController.page().items[ceIdx].source !=
                           modernime::core::CandidateSource::Learned,
                       "ce does not falsely learn 测 when entire word was deleted");
        }
        delController.handle({modernime::fcitx5::KeyKind::Escape, 0, 0});

        // 7. 反例验证 2：光标跳转 / 编辑别处文字不误学字
        delController.setContext("前文", "");
        for (char c : std::string_view("ceshi")) {
            delController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        delController.select(0); // 提交 "测试"
        // 光标跳转至完全不同的位置
        delController.setContext("完全不同位置", "");
        delProvider.flush();
        for (char c : std::string_view("ce")) {
            delController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        const auto ceIdx2 = indexOf(delController.page(), "测");
        if (ceIdx2 < delController.page().items.size()) {
            assertTrue(delController.page().items[ceIdx2].source !=
                           modernime::core::CandidateSource::Learned,
                       "ce does not falsely learn 测 on cursor jump");
        }
        delController.handle({modernime::fcitx5::KeyKind::Escape, 0, 0});

        // 8. 反例验证 3：重置 / 取消组合清除最近提交记录
        delController.setContext("文档", "");
        for (char c : std::string_view("ceshi")) {
            delController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        delController.select(0);
        delController.reset();
        delController.setContext("文档测", ""); // 即使传入有效前缀，由于 reset 也不会触发
        delProvider.flush();
        for (char c : std::string_view("ce")) {
            delController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        const auto ceIdx3 = indexOf(delController.page(), "测");
        if (ceIdx3 < delController.page().items.size()) {
            assertTrue(delController.page().items[ceIdx3].source !=
                           modernime::core::CandidateSource::Learned,
                       "ce does not learn 测 after explicit reset");
        }
        delController.handle({modernime::fcitx5::KeyKind::Escape, 0, 0});
    }

    // -------------------------------------------------------------------------
    // Task 10: 成语/词语输入后删词留字（后缀与内部单字提取）即时提权至首位
    // -------------------------------------------------------------------------
    {
        const auto delLearningPath =
            tempDirectory.path() / "modernime-engine-del-feedback-idiom.sqlite3";

        modernime::pinyin::PinyinDataPaths delPaths;
        delPaths.learningStore = delLearningPath.string();
        modernime::pinyin::PinyinCandidateProvider delProvider(delPaths);
        RecordingHost delHost;
        modernime::fcitx5::ModernIMEController delController(
            delHost, &delProvider);

        // 1. 后缀留字测试：输入 jieshao，选择候选 "介绍"
        delController.setContext("我来", "");
        for (char c : std::string_view("jieshao")) {
            delController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        const auto jieshaoIdx = indexOf(delController.page(), "介绍");
        assertTrue(jieshaoIdx < delController.page().items.size(), "found 介绍 in candidates");
        assertTrue(delController.select(jieshaoIdx), "selected 介绍");
        assertTrue(delHost.commits.back() == "介绍", "committed 介绍");

        // 删去前缀 "介"，留下目标字 "绍"，周边文本更新为 "我来绍"
        delController.setContext("我来绍", "");
        delProvider.flush();

        // 验证即时提权：输入 shao，目标字 "绍" 即跃升为第 1 候选！
        delController.setContext("我来绍", "");
        for (char c : std::string_view("shao")) {
            delController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!delController.page().items.empty(), "has candidates for shao");
        assertTrue(delController.page().items.front().text == "绍",
                   "绍 is immediately promoted to top candidate after suffix extraction");
        delController.handle({modernime::fcitx5::KeyKind::Escape, 0, 0});

        // 2. 4 字成语多步退格与内部单字提取测试：输入 hualongdianjing，选择候选 "画龙点睛"
        delController.setContext("文章", "");
        for (char c : std::string_view("hualongdianjing")) {
            delController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        const auto hldjIdx = indexOf(delController.page(), "画龙点睛");
        assertTrue(hldjIdx < delController.page().items.size(), "found 画龙点睛 in candidates");
        assertTrue(delController.select(hldjIdx), "selected 画龙点睛");

        // 模拟用户连续退格删去 "睛"、"点"，保留 "画龙"
        delController.handle({modernime::fcitx5::KeyKind::Backspace, 0, 0});
        delController.setContext("文章画龙点", "");
        delController.handle({modernime::fcitx5::KeyKind::Backspace, 0, 0});
        delController.setContext("文章画龙", "");

        // 模拟用户删除 "画"，精确定位留下目标字 "龙"
        delController.setContext("文章龙", "");
        delProvider.flush();

        // 验证即时提权：输入 long，目标字 "龙" 稳居第 1 候选！
        delController.setContext("文章龙", "");
        for (char c : std::string_view("long")) {
            delController.handle({modernime::fcitx5::KeyKind::Character, c, 0});
        }
        assertTrue(!delController.page().items.empty(), "has candidates for long");
        assertTrue(delController.page().items.front().text == "龙",
                   "龙 is immediately promoted to top candidate after idiom internal character extraction");
        delController.handle({modernime::fcitx5::KeyKind::Escape, 0, 0});
    }

    return EXIT_SUCCESS;
}
