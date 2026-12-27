#include "modernime/core/candidate_ranker.h"
#include "modernime/core/pinyin_match.h"

#include <array>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <vector>

namespace {

void assertTrue(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "pinyin match test failed: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void testTrustedAbbreviationOrderIsIndependentOfInputOrder() {
    using modernime::core::CandidateRanker;
    using modernime::core::CandidateScore;
    // The unlearned native leader must not form a cycle with a trusted
    // abbreviation and a sufficiently learned alternative.
    for (const auto boost : {0.0, 2.4, 3.0, 4.0}) {
        std::array<std::size_t, 3> permutation{0, 1, 2};
        do {
            std::vector<CandidateScore> original{
                {10, "你好", "ni'hao", 0.0F},
                {66, "拟好", "ni'hao", 0.0F},
                {0, "尼好", "ni'hao", 0.0F},
            };
            original[1].learning_boost = boost;
            std::vector<CandidateScore> candidates;
            for (const auto index : permutation) {
                candidates.push_back(original[index]);
            }
            const auto order = CandidateRanker::rank("nh", candidates);
            const std::array<std::string_view, 3> expected = boost >= 3.0
                ? std::array<std::string_view, 3>{"拟好", "你好", "尼好"}
                : std::array<std::string_view, 3>{"你好", "尼好", "拟好"};
            for (std::size_t index = 0; index < order.size(); ++index) {
                assertTrue(candidates[order[index]].text == expected[index],
                           "trusted/learned/native ranking is transitive across all input permutations");
            }
        } while (std::next_permutation(permutation.begin(), permutation.end()));
    }

    std::vector<CandidateScore> candidates{
        {10, "你好", "ni'hao", 0.0F},
        {80, "拟好", "ni'hao", 0.0F},
        {0, "尼好", "ni'hao", 0.0F},
    };
    candidates[1].learning_boost = 3.0;
    const auto order = CandidateRanker::rank("nh", candidates);
    assertTrue(candidates[order[0]].text == "你好" &&
                   candidates[order[1]].text == "尼好" &&
                   candidates[order[2]].text == "拟好",
               "a strong boost that still loses to the trusted baseline does not promote");
}

} // namespace

int main() {
    using modernime::core::CandidateRanker;
    using modernime::core::CandidateScore;
    using modernime::core::PinyinMatchPolicy;

    testTrustedAbbreviationOrderIsIndependentOfInputOrder();

    // Equal readings share pure matching, never a decoder's authoritative
    // override, and no prior request can reuse a stale spelling result.
    {
        std::vector<CandidateScore> homophones{
            {0, "机构", "ji'gou", 0.0F},
            {1, "鸡狗", "ji'gou", 0.0F},
            {2, "机购", "ji'gou", 0.0F},
            {3, "击鼓", "ji'gu", 0.0F},
        };
        homophones[0].decoded_match_priority = 0;
        homophones[2].decoded_match_priority = 1;
        CandidateRanker::rank("jigou", homophones);
        assertTrue(homophones[0].match_priority == 0 &&
                       homophones[1].match_priority == 2 &&
                       homophones[2].match_priority == 1,
                   "same reading does not share decoder overrides");
        CandidateRanker::rank("jg", homophones);
        assertTrue(homophones[0].match_priority == 0 &&
                       homophones[1].match_priority == 1 &&
                       homophones[2].match_priority == 1,
                   "new input computes rather than using previous request match");
        CandidateRanker::rank("jigu", homophones);
        assertTrue(homophones[3].match_priority == 2 &&
                       homophones[1].match_priority ==
                           PinyinMatchPolicy::priority("jigu", "ji'gou"),
                   "different readings still use their own spelling evidence");
    }

    for (const auto input : {"zdaili", "zidli", "zidail", "z'dai'li", "zi'd'li"}) {
        assertTrue(PinyinMatchPolicy::priority(input, "zi'dai'li") == 1,
                   "full syllables and initials may be mixed without losing abbreviation priority");
    }
    assertTrue(PinyinMatchPolicy::priority("shanghl", "shang'hai'li") == 1,
               "mixed matching follows candidate syllables rather than greedy input segmentation");
    assertTrue(PinyinMatchPolicy::priority("wshaolong", "wang'shao'long") == 1,
               "a digraph syllable may be written fully in mixed input");
    assertTrue(PinyinMatchPolicy::priority("wshlong", "wang'shao'long") == 1,
               "a digraph initial may be mixed with a full syllable");
    assertTrue(PinyinMatchPolicy::priority("zd'aili", "zi'dai'li") == 0,
               "an explicit separator cannot split a candidate syllable");
    assertTrue(PinyinMatchPolicy::priority("zdailix", "zi'dai'li") == 0,
               "mixed matching requires all input and all candidate syllables");
    assertTrue(PinyinMatchPolicy::priority("zdaoli", "zi'dai'li") == 0,
               "mixed matching does not introduce rhyme substitution");

    assertTrue(PinyinMatchPolicy::mixedAbbreviationKeys("wsl").empty(),
               "pure initials bypass mixed query expansion");
    assertTrue(PinyinMatchPolicy::mixedAbbreviationKeys(std::string(49, 'a')).empty(),
               "mixed query input is bounded before expansion");
    const auto boundedKeys = PinyinMatchPolicy::mixedAbbreviationKeys("shangshangshangshangshangshangshangshang");
    assertTrue(boundedKeys.size() <= 64,
               "ambiguous mixed queries never generate exponential aliases");

    assertTrue(PinyinMatchPolicy::canonical("Ni'Hao") == "nihao",
               "canonical pinyin removes separators and lowercases");
    assertTrue(PinyinMatchPolicy::abbreviationKey("ni'hao") == "nh",
               "abbreviation uses syllable initials");
    assertTrue(PinyinMatchPolicy::priority("nihao", "ni'hao") == 2,
               "exact match has highest priority");
    assertTrue(PinyinMatchPolicy::priority("ni'hao", "ni'hao") == 2,
               "separated exact input has highest priority");
    assertTrue(PinyinMatchPolicy::priority("nh", "ni'hao") == 1,
               "abbreviation match has secondary priority");
    assertTrue(PinyinMatchPolicy::priority("nihaoma", "ni'hao") == -1,
               "prefix candidate is marked as incomplete");
    assertTrue(PinyinMatchPolicy::priority("zongguo", "zong'guo") == 2,
               "exact pinyin keeps the highest priority");
    assertTrue(PinyinMatchPolicy::priority("zongguo", "zhong'guo") == 0,
               "fuzzy pinyin does not receive exact-match priority");
    assertTrue(PinyinMatchPolicy::trustedShortAbbreviationMatch(
                   "wsm", "wei'shen'me", "为什么"),
               "common phrase with an exact initial key is trusted");
    assertTrue(!PinyinMatchPolicy::trustedShortAbbreviationMatch(
                   "who", "wo'hen'hao", "我很好"),
               "ordinary English-shaped initials are not broadly trusted");
    assertTrue(PinyinMatchPolicy::trustedShortAbbreviationMatch(
                   "bj", "bei'jing", "北京"),
               "high-frequency initialism bj for 北京 is trusted");
    assertTrue(PinyinMatchPolicy::trustedShortAbbreviationMatch(
                   "dl", "deng'lu", "登录"),
               "high-frequency initialism dl for 登录 is trusted");
    assertTrue(PinyinMatchPolicy::trustedShortAbbreviationMatch(
                   "nh", "ni'hao", "你好"),
               "high-frequency initialism nh for 你好 is trusted");
    assertTrue(PinyinMatchPolicy::trustedShortAbbreviationMatch(
                   "xa", "xi'an", "西安"),
               "high-frequency initialism xa for 西安 is trusted");
    assertTrue(PinyinMatchPolicy::initialsMatch("yqch", "yi'qi'chi"),
               "compound initial ch matches syllables");
    assertTrue(PinyinMatchPolicy::initialsMatch("bj", "bei'jing"),
               "initialsMatch handles regular syllables");

    std::vector<CandidateScore> candidates{
        {0, "你", "ni", 0.0F}, {1, "你好", "ni'hao", 0.0F}};
    const auto order = CandidateRanker::rank("nihao", candidates);
    assertTrue(order.size() == 2 && order[0] == 1,
               "exact candidate outranks a prefix candidate");
    assertTrue(candidates[1].match_priority == 2,
               "ranker stores match priority");

    std::vector<CandidateScore> fuzzyCandidates{
        {0, "中国", "zhong'guo", -100.0F},
        {1, "总过", "zong'guo", 100.0F},
    };
    const auto fuzzyOrder = CandidateRanker::rank("zongguo", fuzzyCandidates);
    assertTrue(fuzzyOrder.size() == 2 && fuzzyOrder[0] == 1,
               "exact pinyin outranks a stronger fuzzy decoder candidate");

    // Typo matching tests (gn <-> ng, mg -> ng, ina <-> ian, uei -> ui, etc.)
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("dign", "ding") == 4,
               "dign typo-matches ding");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("xiagn", "xiang") == 5,
               "xiagn typo-matches xiang");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("zhogn", "zhong") == 5,
               "zhogn typo-matches zhong");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("zhegn", "zheng") == 5,
               "zhegn typo-matches zheng");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("dimg", "ding") == 4,
               "dimg typo-matches ding (m/n adjacent)");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("tina", "tian") == 4,
               "tina typo-matches tian");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("guna", "guan") == 4,
               "guna typo-matches guan");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("shuei", "shui") == 5,
               "shuei typo-matches shui");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("jiou", "jiu") == 4,
               "jiou typo-matches jiu");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("luen", "lun") == 4,
               "luen typo-matches lun");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("lve", "lue") == 3,
               "lve typo-matches lue");

    assertTrue(PinyinMatchPolicy::isTypoPrefix("dig", "ding"),
               "dig is a typo prefix for ding");
    assertTrue(PinyinMatchPolicy::isTypoPrefix("shue", "shui"),
               "shue is a typo prefix for shui");

    assertTrue(PinyinMatchPolicy::isFullTypoMatch("yuedign", "yue'ding"),
               "yuedign is a full typo match for yue'ding");
    assertTrue(PinyinMatchPolicy::isFullTypoMatch("xiagn", "xiang"),
               "xiagn is a full typo match for xiang");
    assertTrue(PinyinMatchPolicy::isFullTypoMatch("zhogn", "zhong"),
               "zhogn is a full typo match for zhong");
    assertTrue(!PinyinMatchPolicy::isFullTypoMatch("nihao", "ni'hao"),
               "exact match is not a typo match");

    assertTrue(PinyinMatchPolicy::priority("yuedign", "yue'ding") == 2,
               "full typo match receives priority 2");
    assertTrue(PinyinMatchPolicy::priority("xiagn", "xiang") == 2,
               "xiagn full typo match receives priority 2");
    assertTrue(PinyinMatchPolicy::priority("zhogn", "zhong") == 2,
               "zhogn full typo match receives priority 2");

    // normalizeTypoInput: debounce, omission, transposition, adjacent keys
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("zhoongguo") == "zhongguo",
               "zhoongguo debounces to zhongguo");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("sheeng") == "sheng",
               "sheeng debounces to sheng");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("good") == "good",
               "English word good retains double vowels");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("see") == "see",
               "common English word see retains double vowels");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("fee") == "fee",
               "common English word fee retains double vowels");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("bee") == "bee",
               "common English word bee retains double vowels");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("app") == "app",
               "common English word app retains double consonants");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("dee") == "de",
               "rare word dee debounces to pinyin de");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("nii") == "ni",
               "nii debounces to pinyin ni");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("shii") == "shi",
               "shii debounces to pinyin shi");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("de'e") == "de'e",
               "explicit separator de'e is preserved without debounce");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("dee", "de") == 3,
               "dee single-bounce matches de consuming 3 bytes");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("nii", "ni") == 3,
               "nii single-bounce matches ni consuming 3 bytes");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("shii", "shi") == 4,
               "shii single-bounce matches shi consuming 4 bytes");
    assertTrue(PinyinMatchPolicy::isFullTypoMatch("dee", "de"),
               "dee is full typo match for de");
    assertTrue(PinyinMatchPolicy::isFullTypoMatch("nii", "ni"),
               "nii is full typo match for ni");
    assertTrue(PinyinMatchPolicy::isFullTypoMatch("shii", "shi"),
               "shii is full typo match for shi");
    assertTrue(!PinyinMatchPolicy::isFullTypoMatch("see", "se"),
               "common English word see is not treated as typo for se");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("garag") == "garag",
               "English prefix garag is protected from typo corruption");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("zhogguo") == "zhongguo",
               "zhogguo omission recovery to zhongguo");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("xuesheg") == "xuesheng",
               "xuesheg omission recovery to xuesheng");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("beijig") == "beijing",
               "beijig omission recovery to beijing");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("pengyo") == "pengyou",
               "pengyo omission recovery to pengyou");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("chifna") == "chifan",
               "chifna transposition to chifan");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("yop") == "you",
               "yop adjacent key slip to you");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("xiab") == "xian",
               "xiab adjacent key slip to xian");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("bucup") == "bucuo",
               "bucup adjacent key slip to bucuo");

    // matchTypoSyllable with omission and adjacent
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("zhog", "zhong") == 4,
               "zhog typo matches zhong");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("yo", "you") == 2,
               "yo typo matches you");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("yop", "you") == 3,
               "yop typo matches you");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("fna", "fan") == 3,
               "fna typo matches fan");

    // isFullTypoMatch with compound words
    assertTrue(PinyinMatchPolicy::isFullTypoMatch("zhogguo", "zhong'guo"),
               "zhogguo is a full typo match for zhong'guo");
    assertTrue(PinyinMatchPolicy::isFullTypoMatch("pengyo", "peng'you"),
               "pengyo is a full typo match for peng'you");
    assertTrue(PinyinMatchPolicy::isFullTypoMatch("beijig", "bei'jing"),
               "beijig is a full typo match for bei'jing");
    assertTrue(!PinyinMatchPolicy::isFullTypoMatch("garag", "ga'rang"),
               "English prefix garag is not considered a typo for ga'rang");

    // Fast typing two-hand and medial vowel transpositions
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("snaqian") == "sanqian",
               "snaqian transposes to sanqian");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("jai") == "jia",
               "jai transposes to jia");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("xai") == "xia",
               "xai transposes to xia");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("qai") == "qia",
               "qai transposes to qia");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("jain") == "jian",
               "jain transposes to jian");
    assertTrue(PinyinMatchPolicy::normalizeTypoInput("gaun") == "guan",
               "gaun transposes to guan");
    assertTrue(PinyinMatchPolicy::isFullTypoMatch("snaqian", "san'qian"),
               "snaqian is a full typo match for san'qian");
    assertTrue(PinyinMatchPolicy::isFullTypoMatch("jai", "jia"),
               "jai is a full typo match for jia");
    assertTrue(PinyinMatchPolicy::isFullTypoMatch("jaiting", "jia'ting"),
               "jaiting is a full typo match for jia'ting");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("jai", "jia") == 3,
               "jai matches jia as typo syllable");
    assertTrue(PinyinMatchPolicy::matchTypoSyllable("sna", "san") == 3,
               "sna matches san as typo syllable");

    // Unseparated pinyin syllable segmentation & abbreviation extraction
    assertTrue(PinyinMatchPolicy::segmentPinyin("wangshaolong") == "wang'shao'long",
               "wangshaolong segments to wang'shao'long");
    assertTrue(PinyinMatchPolicy::segmentPinyin("shenkongcekong") == "shen'kong'ce'kong",
               "shenkongcekong segments to shen'kong'ce'kong");
    assertTrue(PinyinMatchPolicy::abbreviationKey("wangshaolong") == "wsl",
               "unseparated wangshaolong produces abbreviation key wsl");
    assertTrue(PinyinMatchPolicy::initialsMatch("wsl", "wangshaolong"),
               "wsl matches initials of unseparated wangshaolong");

    // Typo lattice DAG: omission, transposition, adjacent key, raw spans, manual '\'' protection
    {
        const auto hasPath = [](const std::vector<modernime::core::TypoPath> &paths,
                                std::string_view decoded,
                                std::string_view rawPreedit) {
            for (const auto &p : paths) {
                if (p.decodedInput == decoded && p.rawPreedit == rawPreedit &&
                    p.editCount == 1) {
                    return true;
                }
            }
            return false;
        };
        const auto xanPaths = PinyinMatchPolicy::generateTypoPaths("xan");
        assertTrue(hasPath(xanPaths, "xian", "xan"),
                   "xan lattice generates xian with raw preedit xan");

        const auto xanchPaths = PinyinMatchPolicy::generateTypoPaths("xanch");
        assertTrue(hasPath(xanchPaths, "xian'ch", "xan'ch"),
                   "xanch lattice generates xian'ch with raw preedit xan'ch");
        assertTrue(xanchPaths.front().segments.size() == 2 &&
                       xanchPaths.front().segments[0].rawStart == 0 &&
                       xanchPaths.front().segments[0].rawEnd == 3 &&
                       xanchPaths.front().segments[1].rawStart == 3 &&
                       xanchPaths.front().segments[1].rawEnd == 5,
                   "xanch lattice preserves exact raw spans [0,3) and [3,5)");

        const auto xanchengPaths = PinyinMatchPolicy::generateTypoPaths("xancheng");
        assertTrue(hasPath(xanchengPaths, "xian'cheng", "xan'cheng"),
                   "xancheng lattice generates xian'cheng with raw preedit xan'cheng");

        const auto jnchPaths = PinyinMatchPolicy::generateTypoPaths("jnch");
        assertTrue(hasPath(jnchPaths, "jin'ch", "jn'ch"),
                   "jnch lattice generates jin'ch with raw preedit jn'ch");
        assertTrue(jnchPaths.front().segments.size() == 2 &&
                       jnchPaths.front().segments[0].rawStart == 0 &&
                       jnchPaths.front().segments[0].rawEnd == 2 &&
                       jnchPaths.front().segments[1].rawStart == 2 &&
                       jnchPaths.front().segments[1].rawEnd == 4,
                   "jnch lattice preserves exact raw spans [0,2) and [2,4)");

        const auto jnchengPaths = PinyinMatchPolicy::generateTypoPaths("jncheng");
        assertTrue(hasPath(jnchengPaths, "jin'cheng", "jn'cheng"),
                   "jncheng lattice generates jin'cheng with raw preedit jn'cheng");

        // Transposition and QWERTY adjacent-key paths
        const auto nihoaPaths = PinyinMatchPolicy::generateTypoPaths("nihoa");
        assertTrue(hasPath(nihoaPaths, "ni'hao", "ni'hoa"),
                   "nihoa lattice generates transposition ni'hao with raw preedit ni'hoa");
        const auto junchengPaths = PinyinMatchPolicy::generateTypoPaths("juncheng");
        assertTrue(hasPath(junchengPaths, "jin'cheng", "jun'cheng"),
                   "juncheng lattice generates adjacent-key jin'cheng with raw preedit jun'cheng");

        // Extra-key correction only consumes one whole malformed syllable.
        using modernime::core::TypoEditKind;
        for (const auto &[raw, decoded, preedit] : {
                 std::array<std::string_view, 3>{"chhangshiti", "chang'shi'ti", "chhang'shi'ti"},
                 std::array<std::string_view, 3>{"shanggshan", "shang'shan", "shangg'shan"},
                 std::array<std::string_view, 3>{"paobbuxunlian", "pao'bu'xun'lian", "pao'bbu'xun'lian"},
                 std::array<std::string_view, 3>{"chjuliqi", "chu'li'qi", "chju'li'qi"},
                 std::array<std::string_view, 3>{"shixcian", "shi'xian", "shi'xcian"},
                 std::array<std::string_view, 3>{"qianjkin", "qian'jin", "qian'jkin"},
                 std::array<std::string_view, 3>{"yuyinshibbie", "yu'yin'shi'bie", "yu'yin'shi'bbie"},
                 std::array<std::string_view, 3>{"xiannshiqi", "xian'shi'qi", "xiann'shi'qi"},
                 std::array<std::string_view, 3>{"chhang'shi", "chang'shi", "chhang'shi"},
             }) {
            auto paths = PinyinMatchPolicy::generateTypoPaths(raw, 4);
            auto found = std::find_if(paths.begin(), paths.end(), [&](const auto &path) {
                return path.primaryEdit == TypoEditKind::ExtraKey && path.decodedInput == decoded;
            });
            assertTrue(found != paths.end() && found->editCount == 1 && found->allSyllablesComplete &&
                           found->rawPreedit == preedit && found->segments.front().rawStart == 0 &&
                           found->segments.back().rawEnd == raw.size(),
                       "extra-key path preserves one edit and every original input byte");
            assertTrue(std::count_if(found->segments.begin(), found->segments.end(), [](const auto &seg) {
                return seg.editKind == TypoEditKind::ExtraKey &&
                       seg.rawEnd - seg.rawStart == seg.syllable.size() + 1;
            }) == 1, "extra-key correction removes exactly one inserted key from exactly one syllable");
        }
        for (const auto raw : {"zhongg", "chengg", "good", "book", "apple", "hngx", "wsm",
                               "nh", "xi'an", "daan", "nihao", "qianjin", "zidong", "ch'hangshi"}) {
            const auto paths = PinyinMatchPolicy::generateTypoPaths(raw, 4);
            assertTrue(std::none_of(paths.begin(), paths.end(), [](const auto &path) {
                return path.primaryEdit == TypoEditKind::ExtraKey;
            }), "no extra-key correction for valid spelling, unfinished prefix, English, initials or crossing separator");
        }

        // A single, verified invalid-syllable correction must remain available
        // while the user extends a composition past the old 32-byte boundary.
        const auto hasCanonicalPath = [](std::string_view raw,
                                         std::string_view intended) {
            const auto paths = PinyinMatchPolicy::generateTypoPaths(raw, 4);
            for (const auto &path : paths) {
                if (path.editCount == 1 &&
                    PinyinMatchPolicy::canonical(path.decodedInput) == intended) {
                    return true;
                }
            }
            return false;
        };
        const std::string cleanPrefix = "zhengliwanchenghoujianchawenjian";
        const std::string typoPrefix = "zhwngliwanchenghoujianchawenjian";
        assertTrue(typoPrefix.size() == 32 &&
                       hasCanonicalPath(typoPrefix, cleanPrefix),
                   "32-byte existing single-edit path stays supported");
        assertTrue(hasCanonicalPath(typoPrefix + "m", cleanPrefix + "m"),
                   "33-byte continuation retains single-edit path");
        assertTrue(hasCanonicalPath(typoPrefix + "mulu", cleanPrefix + "mulu"),
                   "36-byte full continuation retains single-edit path");
        assertTrue(hasCanonicalPath("doannaogengxinhouchongxinqidongwangluofuwu",
                                    "diannaogengxinhouchongxinqidongwangluofuwu"),
                   "independent 42-byte sentence retains single-edit correction");
        assertTrue(hasCanonicalPath("bsnjiayiqianjidejianchabingxianglimiandeshiwu",
                                    "banjiayiqianjidejianchabingxianglimiandeshiwu"),
                   "independent 45-byte sentence retains single-edit correction");
        assertTrue(PinyinMatchPolicy::generateTypoPaths(cleanPrefix + "mulu").empty(),
                   "extended valid full pinyin must not enter the typo lattice");
        assertTrue(PinyinMatchPolicy::generateTypoPaths(cleanPrefix + "m").empty(),
                   "extended valid prefix must not enter the typo lattice");
        assertTrue(PinyinMatchPolicy::generateTypoPaths(typoPrefix + "js").empty(),
                   "extended single-edit path must not treat interior initials as full syllables");
        assertTrue(PinyinMatchPolicy::generateTypoPaths("zhwnglicxsljksxjkljskljskljksljkslj").empty(),
                   "extended correction must not activate arbitrary long initial strings");

        assertTrue(PinyinMatchPolicy::generateTypoPaths(typoPrefix + std::string(17, 'a')).empty(),
                   "bounded single-edit lattice rejects 49-byte input");
        // Other corrections respecting the separator may be legitimate;
        // the specific cross-boundary canonical reading must never appear.
        const std::string separated = "zh'wngliwanchenghoujianchawenjianmulu";
        assertTrue(!hasCanonicalPath(separated, cleanPrefix + "mulu"),
                   "extended typo lattice must not correct across explicit separator");
        for (const auto &path : PinyinMatchPolicy::generateTypoPaths(separated)) {
            for (const auto &segment : path.segments) {
                assertTrue(!(segment.rawStart < 2 && segment.rawEnd > 2),
                           "extended typo segment preserves explicit separator boundary");
            }
        }


        // Manual '\'' protection: typo edges must never merge across explicit separators
        assertTrue(PinyinMatchPolicy::generateTypoPaths("x'anch").empty(),
                   "manual separator x'anch blocks cross-boundary omission merge");
        assertTrue(PinyinMatchPolicy::generateTypoPaths("x'ancheng").empty(),
                   "manual separator x'ancheng blocks cross-boundary omission merge");
        assertTrue(PinyinMatchPolicy::generateTypoPaths("j'nch").empty(),
                   "manual separator j'nch blocks cross-boundary omission merge");
        assertTrue(PinyinMatchPolicy::generateTypoPaths("j'ncheng").empty(),
                   "manual separator j'ncheng blocks cross-boundary omission merge");

        // Normal pinyin, short abbreviations, and English inputs produce zero overhead
        assertTrue(PinyinMatchPolicy::generateTypoPaths("nihao").empty(),
                   "normal full pinyin nihao produces no typo paths");
        assertTrue(PinyinMatchPolicy::generateTypoPaths("beijing").empty(),
                   "normal full pinyin beijing produces no typo paths");
        assertTrue(PinyinMatchPolicy::generateTypoPaths("zhege").empty(),
                   "normal full pinyin zhege produces no typo paths");
        assertTrue(PinyinMatchPolicy::generateTypoPaths("wsm").empty(),
                   "normal abbreviation wsm produces no typo paths");
        assertTrue(PinyinMatchPolicy::generateTypoPaths("jn").empty(),
                   "2-letter abbreviation jn produces no typo paths");
        assertTrue(PinyinMatchPolicy::generateTypoPaths("jun").empty(),
                   "single valid syllable jun produces no typo paths");
        assertTrue(PinyinMatchPolicy::generateTypoPaths("gara").empty(),
                   "English prefix gara produces no typo paths");
        assertTrue(PinyinMatchPolicy::generateTypoPaths("good").empty(),
                   "English word good produces no typo paths");
        assertTrue(PinyinMatchPolicy::generateTypoPaths(std::string(40, 'a')).empty(),
                   "long valid vowel-only input is excluded from typo search");
        assertTrue(PinyinMatchPolicy::matchTypoLatticeSyllable("xanch", "xian") == 3,
                   "lattice matcher aligns xan to xian");
        assertTrue(PinyinMatchPolicy::matchTypoLatticeSyllable("jnch", "jin") == 2,
                   "lattice matcher aligns jn to jin");

        // Separated full-typo matching (omission + nasal/retroflex fuzzy)
        assertTrue(PinyinMatchPolicy::isFullTypoMatch("luo'ye'gui'geng", "luo'ye'gui'gen"),
                   "isFullTypoMatch skips syllable-boundary '\'' for fuzzy tail matching");
        assertTrue(!PinyinMatchPolicy::isFullTypoMatch("ni'h'ao", "ni'hao"),
                   "isFullTypoMatch never crosses intra-syllable '\''");
        assertTrue(!PinyinMatchPolicy::isFullTypoMatch("luo'ye'gui'gen'", "luo'ye'gui'gen"),
                   "isFullTypoMatch rejects trailing '\''");

        // Bounded valid-syllable glide omissions (gui->gu, huan->hun)
        const auto luoyePaths = PinyinMatchPolicy::generateTypoPaths("luoyegugen");
        assertTrue(hasPath(luoyePaths, "luo'ye'gui'gen", "luo'ye'gu'gen") &&
                       luoyePaths.front().usesValidSyllableOmission,
                   "luoyegugen generates valid-syllable glide omission luo'ye'gui'gen");
        const auto luoyeSepPaths = PinyinMatchPolicy::generateTypoPaths("luo'ye'gu'gen");
        assertTrue(hasPath(luoyeSepPaths, "luo'ye'gui'gen", "luo'ye'gu'gen"),
                   "luo'ye'gu'gen preserves manual separators while recovering gui->gu");
        const auto luoyeFuzzyPaths = PinyinMatchPolicy::generateTypoPaths("luoyegugeng");
        assertTrue(hasPath(luoyeFuzzyPaths, "luo'ye'gui'geng", "luo'ye'gu'geng"),
                   "luoyegugeng generates luo'ye'gui'geng for typo+fuzzy recovery");
        const auto xihunPaths = PinyinMatchPolicy::generateTypoPaths("xihun");
        assertTrue(hasPath(xihunPaths, "xi'huan", "xi'hun"),
                   "xihun generates valid-syllable glide omission xi'huan");
        const auto dannaoPaths = PinyinMatchPolicy::generateTypoPaths("dannao", 4);
        assertTrue(hasPath(dannaoPaths, "dian'nao", "dan'nao"),
                   "dannao retains dian'nao alongside lower-cost invalid split");
        const auto dngxiPaths = PinyinMatchPolicy::generateTypoPaths("dngxi", 4);
        assertTrue(hasPath(dngxiPaths, "dong'xi", "dng'xi"),
                   "dngxi includes dong'xi within 4-path budget");

        // A repeated boundary key can be lost without an interior syllable typo.
        assertTrue(hasPath(PinyinMatchPolicy::generateTypoPaths("dianao"), "dian'nao", "dian'ao"),
                   "dianao has a bounded boundary omission path");
        assertTrue(hasPath(PinyinMatchPolicy::generateTypoPaths("wenuan"), "wen'nuan", "wen'uan"),
                   "wenuan has a bounded boundary omission path");
        assertTrue(hasPath(PinyinMatchPolicy::generateTypoPaths("aniu"), "an'niu", "an'iu"),
                   "aniu can restore the repeated n key");
        assertTrue(hasPath(PinyinMatchPolicy::generateTypoPaths("gonguan"), "gong'guan", "gong'uan"),
                   "gonguan can restore the repeated g key");
        const auto ambiguousBoundary = PinyinMatchPolicy::generateTypoPaths("jinian");
        const auto ambiguous = std::find_if(ambiguousBoundary.begin(), ambiguousBoundary.end(),
            [](const auto &path) { return path.decodedInput == "jin'nian"; });
        assertTrue(ambiguous != ambiguousBoundary.end() && ambiguous->usesValidSyllableOmission,
                   "ambiguous legal spelling carries the native lexical protection flag");
        const auto boundaryPaths = PinyinMatchPolicy::generateTypoPaths("dianao");
        const auto boundary = std::find_if(boundaryPaths.begin(), boundaryPaths.end(), [](const auto &path) {
            return path.decodedInput == "dian'nao";
        });
        assertTrue(boundary != boundaryPaths.end() && boundary->segments.size() == 2 &&
                   boundary->segments[0].rawStart == 0 && boundary->segments[0].rawEnd == 4 &&
                   boundary->segments[1].rawStart == 4 && boundary->segments[1].rawEnd == 6,
                   "boundary omission consumes disjoint original spans [0,4), [4,6)");
        assertTrue(!hasPath(PinyinMatchPolicy::generateTypoPaths("dian'ao"), "dian'nao", "dian'ao"),
                   "explicit boundary cannot be crossed for repeated key recovery");

        // Regression guards for valid-syllable preservation & typo/fuzzy prioritization
        assertTrue(PinyinMatchPolicy::normalizeTypoInput("daan") == "daan",
                   "daan preserves double-a boundary instead of collapsing");
        assertTrue(PinyinMatchPolicy::normalizeTypoInput("dee") == "de",
                   "dee debounces repeated e");
        assertTrue(PinyinMatchPolicy::normalizeTypoInput("hunan") == "hunan" &&
                       PinyinMatchPolicy::normalizeTypoInput("jinan") == "jinan",
                   "hunan and jinan avoid spurious -nan vowel swap");
        assertTrue(PinyinMatchPolicy::normalizeTypoInput("tina") == "tian",
                   "tina retains valid -ina -> -ian transposition");
        assertTrue(PinyinMatchPolicy::normalizeTypoInput("zheg") == "zheg" &&
                       PinyinMatchPolicy::normalizeTypoInput("yig") == "yig",
                   "short zheg and yig avoid blind -g -> -ng expansion");
        assertTrue(PinyinMatchPolicy::normalizeTypoInput("guag") == "guang",
                   "guag retains -uag -> -uang expansion");
        assertTrue(PinyinMatchPolicy::priority("jingying", "jin'ying") == 0,
                   "pure nasal fuzzy mismatch preserves priority 0");
    }

    return EXIT_SUCCESS;
}
