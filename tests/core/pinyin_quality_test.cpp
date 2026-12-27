#include "modernime/pinyin/pinyin_candidate_provider.h"
#include "modernime/pinyin/candidate_diagnostics.h"

#include "modernime/core/pinyin_match.h"
#include "native_pinyin_test_baseline.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include <unistd.h>

namespace {

void assertTrue(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "pinyin quality test failed: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

std::size_t indexOf(const modernime::core::CandidatePage &page,
                    std::string_view text) {
    for (std::size_t index = 0; index < page.items.size(); ++index) {
        if (page.items[index].text == text) {
            return index;
        }
    }
    return page.items.size();
}

bool hasUserDictionaryText(const modernime::core::CandidatePage &page,
                           std::string_view text) {
    for (const auto &item : page.items) {
        if (item.text == text &&
            item.source == modernime::core::CandidateSource::UserDictionary) {
            return true;
        }
    }
    return false;
}

class QualityTestEnvironment final {
public:
    QualityTestEnvironment()
        : directory_(createDirectory()),
          isolatedDictionary_(directory_ / "absent-user-dictionary.txt") {
        if (const auto *value = std::getenv("XDG_DATA_HOME")) {
            previousDataHome_ = value;
        }
        std::error_code error;
        std::filesystem::create_directories(directory_ / "modernime", error);
        assertTrue(!error, "isolated quality directory is created");
        std::ofstream dictionary(directory_ / "modernime" /
                                 "user-dictionary.txt");
        dictionary << "ce'shi'zhang'hu'ci'dian\t测试账户词典\t999999\n";
        dictionary.close();
        assertTrue(dictionary.good(),
                   "controlled account dictionary is written");
        assertTrue(::setenv("XDG_DATA_HOME", directory_.c_str(), 1) == 0,
                   "controlled account data home is installed");
        assertTrue(!std::filesystem::exists(isolatedDictionary_),
                   "isolated quality dictionary starts absent");
    }

    ~QualityTestEnvironment() {
        if (previousDataHome_) {
            ::setenv("XDG_DATA_HOME", previousDataHome_->c_str(), 1);
        } else {
            ::unsetenv("XDG_DATA_HOME");
        }
        std::error_code error;
        std::filesystem::remove_all(directory_, error);
    }

    const std::filesystem::path &isolatedDictionary() const {
        return isolatedDictionary_;
    }

private:
    static std::filesystem::path createDirectory() {
        auto pattern = (std::filesystem::temp_directory_path() /
                        "modernime-pinyin-quality-XXXXXX")
                           .string();
        std::vector<char> writablePattern(pattern.begin(), pattern.end());
        writablePattern.push_back('\0');
        const auto *created = ::mkdtemp(writablePattern.data());
        assertTrue(created != nullptr,
                   "unique isolated quality directory is created");
        return created;
    }

    std::filesystem::path directory_;
    std::filesystem::path isolatedDictionary_;
    std::optional<std::string> previousDataHome_;
};

modernime::pinyin::PinyinCandidateProvider
makeProvider(const std::filesystem::path &isolatedDictionary) {
    modernime::pinyin::PinyinDataPaths paths;
    paths.extensionDictionary = MODERNIME_PINYIN_KNOWLEDGE_BUILD_BINARY;
    paths.userDictionary = isolatedDictionary.string();
    modernime::pinyin::PinyinProviderOptions options;
    options.learningEnabled = false;
    options.contextLearningEnabled = false;
    return modernime::pinyin::PinyinCandidateProvider(paths, options);
}

void testQualityProviderIgnoresAccountDictionary(
    const std::filesystem::path &isolatedDictionary) {
    auto provider = makeProvider(isolatedDictionary);
    assertTrue(provider.append("ceshizhanghucidian"),
               "controlled account-dictionary input is accepted");
    assertTrue(!hasUserDictionaryText(provider.page(), "测试账户词典"),
               "quality provider ignores account dictionary data");
}

void testFrequentSentencesAndPartialSelection(
    const std::filesystem::path &isolatedDictionary) {
    auto provider = makeProvider(isolatedDictionary);

    assertTrue(provider.append("jintiantianqihenhao"),
               "weather sentence input is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "今天天气很好",
               "weather sentence is the first candidate");

    provider.reset();
    assertTrue(provider.append("qingbangwodakaiwenjian"),
               "file-opening request input is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "请帮我打开文件",
               "file-opening request is the first candidate");
    const auto phraseIndex = indexOf(provider.page(), "请帮我");
    assertTrue(phraseIndex < provider.page().items.size() && phraseIndex < 5,
               "trusted request prefix is in the top five");
    assertTrue(provider.select(phraseIndex),
               "trusted request prefix can be selected");
    assertTrue(provider.page().rawInput == "dakaiwenjian",
               "partial selection preserves the file-opening suffix");

    provider.reset();
    assertTrue(provider.append("nengbunengbangwokanxia"),
               "ambiguous request input is accepted");
    assertTrue(indexOf(provider.page(), "能不能帮我看下") < 3,
               "semantic ambiguous request is in the top three");
}

// Confirmed short left windows may be reused only during an unchanged
// active composition. Reuse may never cross surrounding-text or dictionary
// publication boundaries, and must not change the selected identity.
void testFragmentWindowReuseBoundaries(
    const std::filesystem::path &isolatedDictionary) {
    namespace pinyin = modernime::pinyin;
    pinyin::PinyinDataPaths paths;
    paths.extensionDictionary = MODERNIME_PINYIN_KNOWLEDGE_BUILD_BINARY;
    const auto dictionary = isolatedDictionary.parent_path() / "fragment-window-user.txt";
    paths.userDictionary = dictionary.string();
    paths.learningStore = (isolatedDictionary.parent_path() / "fragment-window.sqlite3").string();
    pinyin::PinyinProviderOptions options;
    auto shared = pinyin::PinyinCandidateProvider::createSharedResources(paths, options);
    pinyin::PinyinCandidateProvider provider(shared, options);
    provider.setDiagnosticsEnabled(true);
    auto reused = [&] {
        return provider.diagnostics() && provider.diagnostics()->fragmentLeftWindowReused;
    };
    auto checkFirst = [&](std::string_view expected) {
        assertTrue(!provider.page().items.empty() && provider.page().items.front().text == expected,
                   "fragment confirmation preserves the first candidate");
    };
    constexpr auto before = "突然之间，";
    constexpr auto first = "youjimiaode";
    provider.setContext(before, "");
    assertTrue(provider.append(first), "first fragment input accepted");
    checkFirst("有几秒的");
    assertTrue(!reused(), "first left window is independently decoded");
    assertTrue(provider.append("a"), "fragment continuation accepted");
    checkFirst("有几秒的啊");
    assertTrue(reused(), "same unique left window may reuse the confirmed decode");

    provider.reset();
    provider.setContext(before, "");
    assertTrue(provider.append(first), "new composition accepted");
    assertTrue(!reused(), "reset invalidates the left window");
    provider.resetCommitHistory();
    provider.setContext(before, "");
    assertTrue(provider.append("a"), "append after context lifecycle reset accepted");
    checkFirst("有几秒的啊");
    assertTrue(!reused(), "commit-history reset invalidates the left window");

    provider.reset();
    provider.setContext(before, "");
    assertTrue(provider.append(first), "before shared dictionary reload");
    {
        std::ofstream file(dictionary);
        file << "qian'dao\t签到\t100\n";
        assertTrue(file.good(), "isolated dictionary written");
    }
    assertTrue(pinyin::PinyinCandidateProvider::reloadUserDictionary(shared),
               "shared dictionary generation changed");
    assertTrue(provider.append("a"), "append after shared dictionary reload");
    checkFirst("有几秒的啊");
    assertTrue(!reused(), "shared dictionary publication invalidates left-window evidence");

    provider.reset();
    provider.setContext(before, "");
    assertTrue(provider.append(first), "before left-context change");
    provider.setContext("测试计时，", "");
    assertTrue(provider.append("a"), "append after left-context change");
    assertTrue(!reused(), "surrounding text transition invalidates the left window");

    provider.reset();
    provider.setContext(before, "");
    assertTrue(provider.append(first), "before a privacy boundary");
    provider.setContextLearningEnabled(false);
    assertTrue(provider.append("a"), "append without contextual permission");
    assertTrue(!reused(), "a disabled contextual session never reuses a left window");
}

// An ambiguous cold temporal reading must be accessible without writing a
// personal word or replacing a legitimate homophone chosen with Space.
void testDurationInterpretationIsReachable(
    const std::filesystem::path &isolatedDictionary) {
    auto provider = makeProvider(isolatedDictionary);
    for (const auto &[raw, target] : std::vector<std::pair<std::string, std::string>>{
             {"youjimiaodeshunjian", "有几秒的瞬间"},
             {"youjimiaodeyanchi", "有几秒的延迟"}}) {
        provider.reset();
        assertTrue(provider.append(raw), "temporal full-pinyin input accepted");
        const auto index = indexOf(provider.page(), target);
        assertTrue(index < 3, "temporal alternative is within the first three");
        assertTrue(provider.select(index) && provider.page().rawInput.empty(),
                   "duration selection consumes the complete reading");
    }
    // No previous selection. Use a fresh, isolated profile as in a normal
    // first installation; the earlier helper deliberately opts out of context.
    {
        modernime::pinyin::PinyinDataPaths paths;
        paths.extensionDictionary = MODERNIME_PINYIN_KNOWLEDGE_BUILD_BINARY;
        paths.userDictionary = isolatedDictionary.string();
        paths.learningStore = (isolatedDictionary.parent_path() / "fragment-empty.sqlite3").string();
        modernime::pinyin::PinyinProviderOptions options;
        modernime::pinyin::PinyinCandidateProvider fresh(paths, options);
        for (const auto &[before, target] : std::vector<std::pair<std::string, std::string>>{
                 {"测试计时，", "有几秒的瞬间"}, {"", "有几秒的瞬间"},
                 {"既短暂、", "又极妙的瞬间"},
                 {"更换设备时，", "有几秒的瞬间"}, // weak cue across a pause
                 {"更换设备时", "又极妙的瞬间"},  // adjacency stays authoritative
                 {"既朴素，", "又极妙的瞬间"}}) {
            fresh.reset();
            fresh.setContext(before, "");
            assertTrue(fresh.append("youjimiaodeshunjian"), "cold full sentence accepted");
            assertTrue(indexOf(fresh.page(), target) == 0,
                       "conflicting cold interpretations respect overlapping text and context");
        }
        fresh.setContextLearningEnabled(false);
        fresh.reset();
        fresh.setContext("既短暂、", "");
        assertTrue(fresh.append("youjimiaodeshunjian") &&
                   fresh.page().items.front().text == "又极妙的瞬间",
                   "without contextual permission the original ambiguous first choice survives");
    }
    // "一秒" and "疫苗" are both pronounced yi'miao. The fallback must
    // not force the duration above a good lexical reading of the same keys.
    provider.reset();
    assertTrue(provider.append("zhixuyaoyimiao"), "homophone control accepted");
    const auto medical = indexOf(provider.page(), "只需要疫苗");
    const auto second = indexOf(provider.page(), "只需要一秒");
    assertTrue(medical < provider.page().items.size() && second < provider.page().items.size(),
               "both temporal and medical interpretations retain distinct identities");
    assertTrue(medical == 0, "an intact competing lexical reading is not displaced");
    assertTrue(provider.select(medical) && provider.page().rawInput.empty(),
               "medical interpretation commits the complete reading");

}

// A structural alternate is a suggestion among native existing identities,
// not permission to reorder orthogonal high confidence cold readings.
void testNativeBoundaryAlternativeProtections(
    const std::filesystem::path &isolatedDictionary) {
    auto provider = makeProvider(isolatedDictionary);
    // Diverse cold whole-word and long/split pronunciations (including keys
    // unrelated to the original time-measure examples).
    for (const auto &[input, expected, reachable] :
         std::vector<std::tuple<std::string, std::string, std::string>>{
             {"shijian", "时间", "事件"},
             {"chaoshishangpin", "超市商品", ""},
             {"weixinyuyin", "微信语音", "微信"},
             {"youjihangdaima", "有几行代码", "有几"},
             {"youjijianwenjian", "有几件文件", "有几间文件"},
             {"qingbangwobadiannaoshangmianzhengzaidakaidesuoyouwenjianquanbubaocun",
              "请帮我把电脑上面正在打开的所有文件全部保存", ""}}) {
        provider.reset();
        for (const auto key : input)
            assertTrue(provider.append(std::string(1, key)),
                       "each cold reading keystroke is accepted");
        const auto page = provider.page();
        assertTrue(!page.items.empty() && page.items.front().text == expected,
                   "the original cold first candidate is preserved");
        if (!reachable.empty())
            assertTrue(indexOf(page, reachable) < 9,
                       "the original whole-word or sentence is still reachable");
    }
}

void testRepeatedDurationDoesNotHijackUnrelatedContext(
    const std::filesystem::path &isolatedDictionary) {
    modernime::pinyin::PinyinDataPaths paths;
    paths.extensionDictionary = MODERNIME_PINYIN_KNOWLEDGE_BUILD_BINARY;
    paths.userDictionary = isolatedDictionary.string();
    paths.learningStore = (isolatedDictionary.parent_path() / "duration-warm.sqlite3").string();
    modernime::pinyin::PinyinCandidateProvider provider(paths, {});
    const auto compose = [&](std::string_view before, std::string_view raw) {
        provider.reset();
        provider.setContext(before, "");
        for (char key : raw) {
            assertTrue(provider.append(std::string_view(&key, 1)), "sequential contextual typing accepted");
        }
    };
    for (const auto &[before, raw, target, firstRequired] :
         std::vector<std::tuple<std::string, std::string, std::string, bool>>{
             {"这是一个计时测试，", "youjimiaodeshunjian", "有几秒的瞬间", true},
             {"这是一个计时测试，", "youjimiaodeshunjan", "有几秒的瞬间", true},
             {"刚按了开关，", "youjimiaodetingdun", "有几秒的停顿", false},
             {"突然之间，", "youjimiaodeanjing", "有几秒的安静", true}}) {
        compose(before, raw);
        assertTrue(indexOf(provider.page(), target) < (firstRequired ? 1U : 3U),
                   "existing duration choice remains first or within the supported first three");
        // Reproduce actual default commits, without fixing a currently
        // imperfect first choice as the expected answer in the fixture.
        assertTrue(provider.select(0) && provider.page().rawInput.empty(),
                   "actual default selection consumes the entire warmup input");
        assertTrue(provider.flush(), "warmup learning is visible");
    }
    compose("那是一个既荒诞，", "youjimiaodeshunjian");
    assertTrue(provider.page().items.front().text == "又极妙的瞬间",
               "a shared comma alone cannot move the recently learned duration above a different context");
    assertTrue(provider.select(0) && provider.page().rawInput.empty(),
               "unrelated homophone completes the correct full selection");
    compose("这是一个计时测试，", "youjimiaodeshunjian");
    assertTrue(provider.page().items.front().text == "有几秒的瞬间",
               "the matching learned context still selects the intended duration");
}


void testConflictingHomophoneAcrossContexts(const std::filesystem::path &isolatedDictionary) {
    modernime::pinyin::PinyinDataPaths paths;
    paths.extensionDictionary = MODERNIME_PINYIN_KNOWLEDGE_BUILD_BINARY;
    paths.userDictionary = isolatedDictionary.string();
    paths.learningStore = (isolatedDictionary.parent_path() / "conflicting-homophone.sqlite3").string();
    modernime::pinyin::PinyinCandidateProvider provider(paths, {});
    const auto compose = [&](std::string_view before, std::string_view raw) {
        provider.reset();
        provider.setContext(before, "");
        for (char key : raw) assertTrue(provider.append(std::string_view(&key, 1)), "sequential contextual typing");
    };
    compose("钟声过后，", "youjimiaodetingdun");
    assertTrue(provider.select(0) && provider.flush(), "first warmup");
    compose("录像中间，", "youjimiaodeshunjian");
    assertTrue(provider.select(0) && provider.flush(), "second warmup");
    compose("大家屏住呼吸，", "youjimiaodeanjing");
    assertTrue(provider.select(0) && provider.flush(), "third warmup");
    compose("画家捕捉到既古怪，", "youjimiaodeshunjian");
    assertTrue(provider.page().items.front().text == "又极妙的瞬间", "unrelated interpretation preserved");
    assertTrue(provider.select(0) && provider.flush(), "other interpretation learned");
    provider.setDiagnosticsEnabled(true);
    compose("切换镜头时，", "youjimiaodeshunjian");
    if (provider.page().items.front().text != "有几秒的瞬间") {
        const auto *diag = provider.diagnostics();
        std::cerr << "front: " << provider.page().items.front().text << '\n';
        for (const auto &c : diag->scored) {
            if(c.text == "有几秒的瞬间" || c.text == "又极妙的瞬间")
                std::cerr << c.text << " learning=" << c.learning_boost << " context=" << c.context_bonus
                          << " lm=" << c.language_context_bonus << " native=" << c.source_index
                          << " score=" << c.final_score() << " lexical=" << c.is_lexical << '\n';
        }
    }
    assertTrue(provider.page().items.front().text == "有几秒的瞬间",
               "weak contradictory history must not disable corroborated decoding in a fresh context");
    compose("画家捕捉到既古怪，", "youjimiaodeshunjian");
    assertTrue(provider.page().items.front().text == "又极妙的瞬间", "genuine earlier context remains protected");
    assertTrue(provider.select(0) && provider.flush(), "matching repeated preference confirmed");
    compose("切换镜头时，", "youjimiaodeshunjian");
    assertTrue(provider.page().items.front().text == "又极妙的瞬间",
               "fragment repair does not bypass an established opposite preference");
}

void testExplicitAlternativeAcrossContexts(const std::filesystem::path &isolatedDictionary) {
    modernime::pinyin::PinyinDataPaths paths;
    paths.extensionDictionary = MODERNIME_PINYIN_KNOWLEDGE_BUILD_BINARY;
    paths.userDictionary = isolatedDictionary.string();
    paths.learningStore = (isolatedDictionary.parent_path() / "explicit-alternative.sqlite3").string();
    modernime::pinyin::PinyinCandidateProvider provider(paths, {});
    const auto compose = [&](std::string_view before, std::string_view raw) {
        provider.reset();
        provider.setContext(before, "");
        for (char key : raw) assertTrue(provider.append(std::string_view(&key, 1)), "contextual typing");
    };
    compose("钟声过后，", "youjimiaodetingdun");
    assertTrue(provider.select(0) && provider.flush(), "first warmup");
    compose("录像中间，", "youjimiaodeshunjian");
    assertTrue(provider.page().items.front().text == "有几秒的瞬间", "initial interpretation");
    assertTrue(provider.select(0) && provider.flush(), "second warmup");
    compose("大家屏住呼吸，", "youjimiaodeanjing");
    assertTrue(provider.select(0) && provider.flush(), "third warmup");
    compose("画家捕捉到既古怪，", "youjimiaodeshunjian");
    assertTrue(provider.page().items.front().text == "又极妙的瞬间", "native contrary reading retained");
    const auto chosen = indexOf(provider.page(), "有几秒的瞬间");
    assertTrue(chosen > 0 && chosen < provider.page().items.size(), "alternate interpretation explicitly selectable");
    assertTrue(provider.select(chosen) && provider.page().rawInput.empty() && provider.flush(),
               "explicit full alternative selection reaches learning");
    compose("切换镜头时，", "youjimiaodeshunjian");
    std::cerr << "explicit alternative initial rank=" << chosen << " next winner=" << provider.page().items.front().text << '\n';
    assertTrue(provider.page().items.front().text == "有几秒的瞬间",
               "repeated contextual choice is not barred by its learned source in a fresh context");
    assertTrue(chosen < 3, "corroborated alternate reading is visible without page search");

    provider.setDiagnosticsEnabled(true);
    provider.onNegativeFeedback("有几秒的瞬间", "you'ji'miao'de'shun'jian");
    assertTrue(provider.flush(), "feedback reaches the immutable learning snapshot");
    compose("切换镜头时，", "youjimiaodeshunjian");
    assertTrue(provider.page().items.front().text != "有几秒的瞬间",
               "a negatively rated repeated reading cannot use the native-history exception");
    provider.setContextLearningEnabled(false);
    compose("录像中间，", "youjimiaodeshunjian");
    for (const auto &move : provider.diagnostics()->moves)
        assertTrue(move.reason != modernime::pinyin::MoveReason::CorroboratedFragmentRepair,
                   "disabled context cannot grant the fragment history exception");
}

void testOfflineFuzzyTypoAndAbbreviationRecovery(
    const std::filesystem::path &isolatedDictionary) {
    auto provider = makeProvider(isolatedDictionary);

    assertTrue(provider.append("zongguo"),
               "fuzzy initial input is accepted");
    assertTrue(indexOf(provider.page(), "中国") < 3,
               "z/zh fuzzy recovery is in the top three");

    provider.reset();
    assertTrue(provider.append("wsm"),
               "common short abbreviation input is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "为什么",
               "common short abbreviation is the first candidate");

    provider.reset();
    assertTrue(provider.append("bj"),
               "common initialism bj is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "北京",
               "common initialism bj yields 北京 as first candidate");

    provider.reset();
    assertTrue(provider.append("dl"),
               "common initialism dl is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "登录",
               "common initialism dl yields 登录 as first candidate");

    provider.reset();
    assertTrue(provider.append("who"), "ordinary English input is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "who",
               "ordinary English remains the first candidate");

    provider.reset();
    assertTrue(provider.append("fact"), "ordinary English word fact is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "fact",
               "English word fact is the first candidate");

    provider.reset();
    assertTrue(provider.append("good"), "ordinary English word good is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "good",
               "English word good is the first candidate");

    provider.reset();
    assertTrue(provider.append("apple"), "ordinary English word apple is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "apple",
               "English word apple is the first candidate");

    provider.reset();
    assertTrue(provider.append("test"), "ordinary English word test is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "test",
               "English word test is the first candidate");

    provider.reset();
    assertTrue(provider.append("can"), "dual-attribute word can is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().source !=
                       modernime::core::CandidateSource::Raw,
               "exact Chinese full-pinyin remains first candidate for can");
    assertTrue(provider.page().items.size() > 1 &&
                   provider.page().items[1].text == "can",
               "English word can is immediately available as second candidate");

    // English prefix predictions
    provider.reset();
    assertTrue(provider.append("gara"), "English prefix gara is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "garage",
               "gara predicts garage as first candidate");
    assertTrue(provider.page().items.size() > 1 &&
                   provider.page().items[1].text == "gara",
               "gara keeps raw input as second candidate");
    assertTrue(provider.page().preedit == "gara",
               "gara preedit is clean raw input");

    provider.reset();
    assertTrue(provider.append("garag"), "English prefix garag is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "garage",
               "garag predicts garage as first candidate");

    provider.reset();
    assertTrue(provider.append("appl"), "English prefix appl is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "apple",
               "appl predicts apple as first candidate");

    provider.reset();
    assertTrue(provider.append("syst"), "English prefix syst is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "system",
               "syst predicts system as first candidate");

    provider.reset();
    assertTrue(provider.append("windo"), "English prefix windo is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "window",
               "windo predicts window as first candidate");

    // Chinese prefix non-regression tests: beij, shangh
    provider.reset();
    assertTrue(provider.append("beij"), "Chinese prefix beij is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "北京",
               "beij yields 北京 as first candidate without English hijacking");

    provider.reset();
    assertTrue(provider.append("shangh"), "Chinese prefix shangh is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "上海",
               "shangh yields 上海 as first candidate without English hijacking");

    provider.reset();
    assertTrue(provider.append("xign"),
               "common transposition input is accepted");
    bool foundCorrectedXing = false;
    for (const auto &candidate : provider.page().items) {
        if (candidate.source != modernime::core::CandidateSource::Raw &&
            modernime::core::PinyinMatchPolicy::canonical(
                candidate.fullPinyin) == "xing") {
            foundCorrectedXing = true;
            break;
        }
    }
    assertTrue(foundCorrectedXing,
               "transposed input exposes a corrected xing candidate");

    // Fast typing typo and daily colloquial phrase regression tests
    provider.reset();
    assertTrue(provider.append("snaqian"), "snaqian is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "三千",
               "snaqian yields 三千 as first candidate");

    provider.reset();
    assertTrue(provider.append("dataikuaile"), "dataikuaile is accepted");
    assertTrue(indexOf(provider.page(), "打太快了") < 10,
               "dataikuaile yields 打太快了 in top candidates");

    provider.reset();
    assertTrue(provider.append("jai"), "jai is accepted");
    NativePinyinTestBaseline nativeBaseline;
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == nativeBaseline.candidate("jia"),
               "jai preserves the corrected jia model's first candidate");

    provider.reset();
    assertTrue(provider.append("jaiting"), "jaiting is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "家庭",
               "jaiting yields 家庭 as first candidate");

    provider.reset();
    assertTrue(provider.append("sna"), "sna is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "三",
               "sna yields 三 as first candidate");

    provider.reset();
    assertTrue(provider.append("jairen"), "jairen is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "家人",
               "jairen yields 家人 as first candidate");

    provider.reset();
    assertTrue(provider.append("dajai"), "dajai is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "大家",
               "dajai yields 大家 as first candidate");

    provider.reset();
    assertTrue(provider.append("xaitian"), "xaitian is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "夏天",
               "xaitian yields 夏天 as first candidate");

    provider.reset();
    assertTrue(provider.append("tainqi"), "tainqi is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "天气",
               "tainqi yields 天气 as first candidate");

    provider.reset();
    assertTrue(provider.append("taiojian"), "taiojian is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "条件",
               "taiojian yields 条件 as first candidate");

    provider.reset();
    assertTrue(provider.append("xaiocheng"), "xaiocheng is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "小城",
               "xaiocheng yields 小城 as first candidate");

    provider.reset();
    assertTrue(provider.append("gaungzhou"), "gaungzhou is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "广州",
               "gaungzhou yields 广州 as first candidate");

    provider.reset();
    assertTrue(provider.append("cnating"), "cnating is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "餐厅",
               "cnating yields 餐厅 as first candidate");

    provider.reset();
    assertTrue(provider.append("znatong"), "znatong is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "赞同",
               "znatong yields 赞同 as first candidate");

    provider.reset();
    assertTrue(provider.append("zhnagsan"), "zhnagsan is accepted");
    assertTrue(!provider.page().items.empty() &&
                   provider.page().items.front().text == "张三",
               "zhnagsan yields 张三 as first candidate");
}

void testEnglishDefinitionQualityScenarios(
    const std::filesystem::path &isolatedDictionary) {
    modernime::pinyin::PinyinDataPaths paths;
    paths.userDictionary = isolatedDictionary.string();
    modernime::pinyin::PinyinProviderOptions options;
    options.englishDefinitionEnabled = true;

    modernime::pinyin::PinyinCandidateProvider provider(paths, options);

    // 1. 纯英文置顶词 (apple) -> 首选携带中文释义 annotation，无独立释义条目
    assertTrue(provider.append("apple"), "apple is accepted");
    assertTrue(!provider.page().items.empty(), "apple has at least 1 candidate");
    assertTrue(provider.page().items[0].text == "apple", "apple is top candidate");
    assertTrue(provider.page().items[0].annotation == "苹果；家伙",
               "apple translation is 苹果；家伙");
    for (const auto &item : provider.page().items) {
        assertTrue(item.source != modernime::core::CandidateSource::EnglishDefinition,
                   "no independent EnglishDefinition item for apple");
    }

    // 2. 前缀补全置顶词 (gara -> garage) -> garage 携带释义 annotation，第 2 位保留 gara
    provider.reset();
    assertTrue(provider.append("gara"), "gara is accepted");
    assertTrue(provider.page().items.size() >= 2, "gara has at least 2 candidates");
    assertTrue(provider.page().items[0].text == "garage", "garage is top candidate for gara");
    assertTrue(provider.page().items[0].annotation == "车库；汽车修理厂",
               "garage translation is 车库；汽车修理厂");
    assertTrue(provider.page().items[1].text == "gara",
               "raw gara is at position 1 without being shifted by definition item");

    // 3. 中文排第 1 (like -> 立刻) -> 绝对不附加释义
    provider.reset();
    assertTrue(provider.append("like"), "like is accepted");
    assertTrue(!provider.page().items.empty(), "like has candidates");
    assertTrue(provider.page().items.front().text == "立刻", "立刻 is top candidate for like");
    assertTrue(provider.page().items.front().annotation.empty(),
               "no definition annotation when Chinese is top candidate for like");

    // 4. 单音节拼音英文沉底 (de -> 的) -> 绝对不附加释义
    provider.reset();
    assertTrue(provider.append("de"), "de is accepted");
    assertTrue(!provider.page().items.empty(), "de has candidates");
    assertTrue(provider.page().items.front().text == "的", "的 is top candidate for de");
    assertTrue(provider.page().items.front().annotation.empty(),
               "no definition annotation when single-syllable Chinese is top candidate for de");

    // 5. 3字母简拼/缩写 (wsl / git) -> 严禁展示生僻缩写释义（如“威塞尔斯布隆病毒”或“饭桶”）抢占候选
    provider.reset();
    assertTrue(provider.append("wsl"), "wsl is accepted");
    assertTrue(!provider.page().items.empty(), "wsl has candidates");
    assertTrue(provider.page().items.front().source != modernime::core::CandidateSource::Raw,
               "wsl top candidate is Chinese rather than raw wsl");
    assertTrue(provider.page().items.front().annotation.empty(),
               "no obscure virus translation annotation on wsl");

    provider.reset();
    assertTrue(provider.append("git"), "git is accepted");
    assertTrue(!provider.page().items.empty(), "git has candidates");
    assertTrue(provider.page().items.front().annotation.empty(),
               "3-letter developer term git does not show slang translation annotation");

    // 6. 选词行为：选中第 1 位英文候选或第 2 位 gara，立即上屏并清空
    provider.reset();
    assertTrue(provider.append("apple"), "apple re-entered");
    assertTrue(provider.select(0), "selecting apple candidate succeeds");
    assertTrue(provider.page().items.empty(), "composition cleared after selecting apple");

    provider.reset();
    assertTrue(provider.append("gara"), "gara re-entered");
    assertTrue(provider.select(1), "selecting gara candidate succeeds");
    assertTrue(provider.page().items.empty(), "composition cleared after selecting gara");
}

void testExpandedLexiconAndAntiHijackingScenarios(
    const std::filesystem::path &isolatedDictionary) {
    auto provider = makeProvider(isolatedDictionary);

    struct LexiconTestCase {
        std::string_view pinyin;
        std::string_view expected;
        std::size_t maxRank;
    };

    // 1. Newly expanded historical and modern luminaries & compound surnames
    const std::vector<LexiconTestCase> nameCases = {
        {"zhugeliang", "诸葛亮", 3},
        {"qianxuesen", "钱学森", 3},
        {"aiyinsitan", "爱因斯坦", 3},
        {"yuchijingde", "尉迟敬德", 3},
        {"linghuchong", "令狐冲", 3},
        {"zhaliangyong", "查良镛", 3},
        {"liangsicheng", "梁思成", 3},
        {"linhuiyin", "林徽因", 3},
    };

    for (const auto &tc : nameCases) {
        provider.reset();
        assertTrue(provider.append(tc.pinyin),
                   std::string("append name input: ") + std::string(tc.pinyin));
        const auto idx = indexOf(provider.page(), tc.expected);
        assertTrue(idx < tc.maxRank,
                   std::string("name ") + std::string(tc.expected) + " for " +
                   std::string(tc.pinyin) + " should be within rank " +
                   std::to_string(tc.maxRank) + ", but got index " +
                   std::to_string(idx));
    }

    // 2. Newly expanded daily expressions
    const std::vector<LexiconTestCase> dailyCases = {
        {"zenmeliao", "怎么了", 3},
        {"zenmeban", "怎么办", 3},
        {"chabuduo", "差不多", 3},
        {"kaiwanxiao", "开玩笑", 3},
        {"shuashipin", "刷视频", 3},
        {"shuapengyouquan", "刷朋友圈", 3},
        {"wuxianyijin", "五险一金", 3},
        {"nianzhongjiang", "年终奖", 3},
    };

    for (const auto &tc : dailyCases) {
        provider.reset();
        assertTrue(provider.append(tc.pinyin),
                   std::string("append daily input: ") + std::string(tc.pinyin));
        const auto idx = indexOf(provider.page(), tc.expected);
        assertTrue(idx < tc.maxRank,
                   std::string("daily expression ") + std::string(tc.expected) +
                   " for " + std::string(tc.pinyin) + " should be within rank " +
                   std::to_string(tc.maxRank) + ", but got index " +
                   std::to_string(idx));
    }

    // 3. Newly expanded domain terminology (IT/AI, medical, law, finance)
    const std::vector<LexiconTestCase> domainCases = {
        {"xiangliangshujuku", "向量数据库", 3},
        {"jiansuozengqiang", "检索增强", 3},
        {"naocuzhong", "脑卒中", 3},
        {"juanjishenjingwangluo", "卷积神经网络", 3},
        {"zhishichanquan", "知识产权", 3},
        {"zichanfuzhaibiao", "资产负债表", 3},
        {"xianjinliuliangbiao", "现金流量表", 3},
    };

    for (const auto &tc : domainCases) {
        provider.reset();
        assertTrue(provider.append(tc.pinyin),
                   std::string("append domain input: ") + std::string(tc.pinyin));
        const auto idx = indexOf(provider.page(), tc.expected);
        assertTrue(idx < tc.maxRank,
                   std::string("domain term ") + std::string(tc.expected) +
                   " for " + std::string(tc.pinyin) + " should be within rank " +
                   std::to_string(tc.maxRank) + ", but got index " +
                   std::to_string(idx));
    }

    // 4. Strict anti-hijacking validation: common words remain top candidate (#1)
    const std::vector<std::pair<std::string_view, std::string_view>> commonTopCases = {
        {"nihao", "你好"},
        {"diannao", "电脑"},
        {"zhongguo", "中国"},
        {"beijing", "北京"},
        {"shanghai", "上海"},
        {"xiexie", "谢谢"},
        {"gongzuo", "工作"},
        {"xuexi", "学习"},
        {"mingtian", "明天"},
        {"jintian", "今天"},
        {"shijian", "时间"},
        {"de", "的"},
        {"shi", "是"},
        {"ni", "你"},
        {"wo", "我"},
    };

    for (const auto &[pinyin, expectedTop] : commonTopCases) {
        provider.reset();
        assertTrue(provider.append(pinyin),
                   std::string("append common word: ") + std::string(pinyin));
        assertTrue(!provider.page().items.empty(),
                   std::string("candidates exist for common word: ") + std::string(pinyin));
        assertTrue(provider.page().items.front().text == expectedTop,
                   std::string("common word ") + std::string(expectedTop) +
                   " for " + std::string(pinyin) + " must remain top 1, but got " +
                   provider.page().items.front().text);
    }
}

void testExpandedLexiconAndPolyphonicCalibration(
    const std::filesystem::path &isolatedDictionary) {
    auto provider = makeProvider(isolatedDictionary);
    NativePinyinTestBaseline nativeBaseline;
    const bool legacyProfile = nativeBaseline.hasAuditedLegacyProfile();

    struct PhraseAssertion {
        std::string_view input;
        std::string_view expectedText;
        std::string_view expectedFullPinyin;
        std::size_t maxRank;
    };

    const std::vector<PhraseAssertion> cases = {
        // 16 acceptance target words (must be rank 0 with full input consumption)
        {"houxuanlan", "候选栏", "hou'xuan'lan", 0},
        {"jianpan", "键盘", "jian'pan", 0},
        {"shangxiawen", "上下文", "shang'xia'wen", 0},
        {"jiantieban", "剪贴板", "jian'tie'ban", 0},
        {"shebeishu", "设备树", "she'bei'shu", 0},
        {"qudongchengxu", "驱动程序", "qu'dong'cheng'xu", 0},
        {"jiaochabianyi", "交叉编译", "jiao'cha'bian'yi", 0},
        {"qianrushi", "嵌入式", "qian'ru'shi", 0},
        {"chongqing", "重庆", "chong'qing", 0},
        {"chongyang", "重阳", "chong'yang", 0},
        {"yinhang", "银行", "yin'hang", 0},
        {"yinyue", "音乐", "yin'yue", 0},
        {"kuaile", "快乐", "kuai'le", 0},
        {"lvse", "绿色", "lv'se", 0},
        {"nver", "女儿", "nv'er", 0},
        {"lvewei", "略微", "lve'wei", 0},
        {"luewei", "略微", "lve'wei", 0},
        // Calibrated polyphonic compound words repaired from baseline pypinyin errors
        {"tanchuchuangkou", "弹出窗口", "tan'chu'chuang'kou", 0},
        {"duochongjicheng", "多重继承", "duo'chong'ji'cheng", 0},
        {"fangfachongzai", "方法重载", "fang'fa'chong'zai", 0},
        {"tiaoyou", "调优", "tiao'you", 0},
        {"baolijiefa", "暴力解法", "bao'li'jie'fa", 0},
        {"bianchangcanshu", "变长参数", "bian'chang'can'shu", 0},
        {"zhuijianpan", "椎间盘", "zhui'jian'pan", 0},
        {"sifudianji", "伺服电机", "si'fu'dian'ji", 0},
        {"zengyinquan", "曾荫权", "zeng'yin'quan", 0},
        {"dubolin", "都柏林", "du'bo'lin", 0},
        {"shanxiongxin", "单雄信", "shan'xiong'xin", 0},
        {"dachangjin", "大长今", "da'chang'jin", 0},
        {"duopule", "多普勒", "duo'pu'le", 0},
        {"elegangzhou", "俄勒冈州", "e'le'gang'zhou", 0},
        {"chuanxiong", "川芎", "chuan'xiong", 0},
        {"bisai", "鼻塞", "bi'sai", 1},
        {"changdu", "昌都", "chang'du", 1},
        {"zhuankou", "沌口", "zhuan'kou", 1},
    };

    for (const auto &tc : cases) {
        provider.reset();
        assertTrue(provider.append(tc.input),
                   std::string("append input: ") + std::string(tc.input));
        const auto &page = provider.page();
        const auto idx = indexOf(page, tc.expectedText);
        const bool auditedLegacyTerm = legacyProfile && tc.input == "tiaoyou";
        assertTrue((auditedLegacyTerm ? idx <= 15 : idx <= tc.maxRank) &&
                       idx < page.items.size(),
                   std::string("candidate ") + std::string(tc.expectedText) +
                       " for " + std::string(tc.input) + " got rank " +
                       std::to_string(idx) +
                       (auditedLegacyTerm ? " (audited legacy max allowed: 15)" :
                        " ranks <= " + std::to_string(tc.maxRank)));
        assertTrue(page.items[idx].fullPinyin == tc.expectedFullPinyin,
                   std::string("fullPinyin for ") + std::string(tc.expectedText) +
                       " is " + std::string(tc.expectedFullPinyin));
        assertTrue(page.items[idx].consumedInputBytes == tc.input.size(),
                   std::string("consumedInputBytes for ") +
                       std::string(tc.expectedText) + " consumes full input");
        assertTrue(provider.select(idx),
                   std::string("selecting ") + std::string(tc.expectedText) +
                       " succeeds");
        assertTrue(provider.page().items.empty() &&
                       provider.page().rawInput.empty(),
                   std::string("selecting ") + std::string(tc.expectedText) +
                       " leaves zero residual input");
    }

    // Core single-syllable, abbreviation, and English non-regression checks
    struct NonRegressionCase {
        std::string_view input;
        std::string_view expectedText;
        std::size_t maxRank;
    };
    const std::vector<NonRegressionCase> regressions = {
        {"de", "的", 0},
        {"shi", "是", 0},
        {"yi", "一", 2},
        {"jian", "见", 0},
        {"sm", "什么", 0},
        {"gn", "功能", 0},
        {"zw", "中文", 0},
        {"see", "see", 0},
        {"fee", "fee", 0},
        {"apple", "apple", 0},
    };
    for (const auto &rc : regressions) {
        provider.reset();
        assertTrue(provider.append(rc.input),
                   std::string("append regression input: ") +
                       std::string(rc.input));
        const auto idx = indexOf(provider.page(), rc.expectedText);
        assertTrue(idx <= rc.maxRank,
                   std::string("regression candidate ") +
                       std::string(rc.expectedText) + " for " +
                       std::string(rc.input) + " stays at rank <= " +
                       std::to_string(rc.maxRank));
    }
}

} // namespace

int main() {
    QualityTestEnvironment environment;
    testQualityProviderIgnoresAccountDictionary(
        environment.isolatedDictionary());
    testFrequentSentencesAndPartialSelection(environment.isolatedDictionary());
    testFragmentWindowReuseBoundaries(environment.isolatedDictionary());
    testDurationInterpretationIsReachable(environment.isolatedDictionary());
    testRepeatedDurationDoesNotHijackUnrelatedContext(environment.isolatedDictionary());
    testConflictingHomophoneAcrossContexts(environment.isolatedDictionary());
    testNativeBoundaryAlternativeProtections(environment.isolatedDictionary());
    testExplicitAlternativeAcrossContexts(environment.isolatedDictionary());
    testOfflineFuzzyTypoAndAbbreviationRecovery(
        environment.isolatedDictionary());
    testEnglishDefinitionQualityScenarios(environment.isolatedDictionary());
    testExpandedLexiconAndAntiHijackingScenarios(
        environment.isolatedDictionary());
    testExpandedLexiconAndPolyphonicCalibration(
        environment.isolatedDictionary());
    return EXIT_SUCCESS;
}
