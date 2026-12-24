#include "modernime/core/learning_store.h"
#include "modernime/fcitx5/engine.h"
#include "modernime/pinyin/pinyin_candidate_provider.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace {
using modernime::fcitx5::KeyKind;
using modernime::core::LearningSnapshot;

struct Host final : modernime::fcitx5::EngineHost {
    void publishPage(const modernime::core::CandidatePage &) override {}
    void commit(std::string_view text) override { committed = text; }
    std::optional<modernime::fcitx5::TextEditContext> editContext;
    std::optional<modernime::fcitx5::TextEditContext> textEditContext() const override { return editContext; }
    bool replaceSurrounding(std::string_view, std::string_view, std::string_view) override {
        ++replacementCalls;
        return true;
    }
    int replacementCalls = 0;
    std::string committed;
};

class PersonalizationControllerRegression : public testing::Test {
protected:
    virtual std::string learningFilename() const { return "learning.sqlite3"; }
    void SetUp() override {
        std::string pattern = (std::filesystem::temp_directory_path() /
                               "modernime-controller-XXXXXX").string();
        ASSERT_NE(mkdtemp(pattern.data()), nullptr);
        root = pattern;
        modernime::pinyin::PinyinDataPaths paths;
        paths.learningStore = (root / learningFilename()).string();
        paths.userDictionary = (root / "user.dict").string();
        provider = std::make_unique<modernime::pinyin::PinyinCandidateProvider>(paths);
        controller = std::make_unique<modernime::fcitx5::ModernIMEController>(host, provider.get());
    }
    void TearDown() override {
        controller.reset();
        provider.reset();
        std::filesystem::remove_all(root);
    }
    void type(std::string_view input) {
        for (char c : input) {
            ASSERT_TRUE(controller->handle({KeyKind::Character, c, 0}));
        }
    }
    void commit(std::string_view input, std::string_view text) {
        type(input);
        const auto &items = controller->page().items;
        std::size_t index = 0;
        while (index < items.size() && items[index].text != text) { ++index; }
        ASSERT_LT(index, items.size());
        ASSERT_TRUE(controller->select(index));
    }
    std::shared_ptr<const LearningSnapshot> snapshot() {
        EXPECT_TRUE(provider->flush());
        modernime::core::LearningStore store(root / learningFilename());
        EXPECT_TRUE(store.openReadOnly());
        return store.snapshot();
    }
    Host host;
    std::filesystem::path root;
    std::unique_ptr<modernime::pinyin::PinyinCandidateProvider> provider;
    std::unique_ptr<modernime::fcitx5::ModernIMEController> controller;
};


class LearningEditControllerRegression : public PersonalizationControllerRegression,
                                         public testing::WithParamInterface<const char *> {
protected:
    std::string learningFilename() const override { return GetParam(); }

    void unavailableContext() {
        controller->setContext("", "", modernime::fcitx5::ContextAvailability::Unavailable);
    }

    void backspaceTwice() {
        EXPECT_FALSE(controller->handle({KeyKind::Backspace, 0, 0}));
        EXPECT_FALSE(controller->handle({KeyKind::Backspace, 0, 0}));
    }

    void document(std::string before, std::string after = "") {
        std::size_t cursor = 0;
        for (unsigned char ch : before) if ((ch & 0xc0) != 0x80) ++cursor;
        host.editContext = modernime::fcitx5::TextEditContext{before, after, cursor};
        controller->setContext(std::move(before), std::move(after));
    }

    void rawEnter(std::string_view text) {
        type(text);
        ASSERT_TRUE(controller->handle({KeyKind::Enter, 0, 0}));
        ASSERT_EQ(host.committed, text);
    }

    void deleteAsciiWord(std::string text, std::string prefix = "", std::string suffix = "") {
        document(prefix + text, suffix);
        while (!text.empty()) {
            EXPECT_FALSE(controller->handle({KeyKind::Backspace, 0, 0}));
            text.pop_back();
            document(prefix + text, suffix);
        }
    }

    void expectFeedback(std::string_view word, std::string_view pinyin, int feedback) {
        const auto state = snapshot();
        const auto *entry = state->entry(word, pinyin, "", "");
        ASSERT_NE(entry, nullptr);
        EXPECT_EQ(entry->negativeFeedback, feedback);
    }
};

TEST_P(LearningEditControllerRegression, LearningDisableDiscardsPendingTerminalFeedback) {
    unavailableContext();
    commit("ceshi", "侧室");
    modernime::fcitx5::ControllerOptions options;
    options.learningEnabled = false;
    controller->setOptions(options);
    options.learningEnabled = true;
    controller->setOptions(options);
    backspaceTwice();
    expectFeedback("侧室", "ceshi", 0);

    // New selections after reenabling still support normal terminal feedback.
    commit("ceshi", "侧室");
    backspaceTwice();
    expectFeedback("侧室", "ceshi", 1);
}

TEST_P(LearningEditControllerRegression, FocusedHostResetDiscardsPendingTerminalFeedback) {
    unavailableContext();
    commit("ceshi", "侧室");
    // GTK-style reset: keep existing pairing behavior, but old feedback may
    // not be attributed to unrelated backspaces after the host resets editing.
    controller->resetPreedit();
    unavailableContext();
    backspaceTwice();
    expectFeedback("侧室", "ceshi", 0);

    commit("ceshi", "侧室");
    backspaceTwice();
    expectFeedback("侧室", "ceshi", 1);
}

TEST_P(LearningEditControllerRegression, SensitiveAndFocusTransitionsDoNotRetainTerminalFeedback) {
    unavailableContext();
    commit("ceshi", "侧室");
    controller->setSensitive(true);
    backspaceTwice();
    controller->setSensitive(false);
    unavailableContext();
    backspaceTwice();
    expectFeedback("侧室", "ceshi", 0);

    commit("ceshi", "侧室");
    controller->reset();
    unavailableContext();
    backspaceTwice();
    expectFeedback("侧室", "ceshi", 0);

    commit("ceshi", "侧室");
    backspaceTwice();
    expectFeedback("侧室", "ceshi", 1);
}


TEST_P(LearningEditControllerRegression, RawEnglishFullDeletionInValidDocumentRecordsFeedback) {
    document("前", "后");
    rawEnter("frontened");
    document("前frontened", "后");
    auto state = snapshot();
    const auto *word = state->entry("frontened", "frontened", "前", "后");
    ASSERT_NE(word, nullptr);
    EXPECT_EQ(word->frequency, 1);
    // Raw Enter does not own an explicit Ctrl+Shift+Backspace undo. Normal
    // application deletion is independent of that composition-restoring action.
    EXPECT_FALSE(controller->handle({KeyKind::UndoCommit, 0, 0}));
    EXPECT_EQ(host.replacementCalls, 0);
    const auto selectedAt = word->lastSelectedMs;
    deleteAsciiWord("frontened", "前", "后");
    expectFeedback("frontened", "frontened", 1);
    state = snapshot();
    EXPECT_LT(state->boostAt("frontened", "frontened", selectedAt), 0.0);
    EXPECT_EQ(state->contextBoost("frontened", "frontened", "前", "后",
                                  selectedAt), 0.0);
}

TEST_P(LearningEditControllerRegression, RawEnglishPartialDeletionDoesNotPunishOrLearnFragment) {
    document("");
    rawEnter("frontened");
    document("frontened");
    EXPECT_FALSE(controller->handle({KeyKind::Backspace, 0, 0}));
    document("frontene");
    type("d");
    expectFeedback("frontened", "frontened", 0);
    const auto state = snapshot();
    EXPECT_FALSE(state->hasPositiveFrequency("frontene", "frontened"));
    EXPECT_FALSE(state->hasPositiveFrequency("frontene", "frontene"));
}

TEST_P(LearningEditControllerRegression, RawEnglishSelectionAndUnrelatedDocumentDoNotPunish) {
    document("left", "right");
    rawEnter("frontened");
    document("leftfrontened", "right");
    // Moving the caret through the committed word or replacing it with
    // unrelated document text does not prove deletion of the tracked word.
    document("leftfront", "enedright");
    document("left", "frontenedright");
    document("leftreplacement", "right");
    type("n");
    const auto state = snapshot();
    const auto *word = state->entry("frontened", "frontened", "left", "right");
    ASSERT_NE(word, nullptr);
    EXPECT_EQ(word->negativeFeedback, 0);
    const auto *generic = state->entry("frontened", "frontened", "", "");
    EXPECT_TRUE(generic == nullptr || generic->negativeFeedback == 0);
}

TEST_P(LearningEditControllerRegression, RawEnglishPrivacyAndPinyinPolicyDoNotCreateFeedback) {
    document("");
    rawEnter("nihao");
    deleteAsciiWord("nihao");
    EXPECT_FALSE(snapshot()->hasPositiveFrequency("nihao", "nihao"));
    EXPECT_EQ(snapshot()->entry("nihao", "nihao", "", ""), nullptr);

    modernime::fcitx5::ControllerOptions options;
    options.learningEnabled = false;
    controller->setOptions(options);
    rawEnter("frontened");
    options.learningEnabled = true;
    controller->setOptions(options);
    deleteAsciiWord("frontened");
    EXPECT_EQ(snapshot()->entry("frontened", "frontened", "", ""), nullptr);

    controller->setSensitive(true);
    rawEnter("frontend");
    controller->setSensitive(false);
    deleteAsciiWord("frontend");
    EXPECT_EQ(snapshot()->entry("frontend", "frontend", "", ""), nullptr);
}

TEST_P(LearningEditControllerRegression, RawEnglishTerminalAndFocusKeepExistingBoundaries) {
    unavailableContext();
    rawEnter("frontened");
    for (int i = 0; i < 9; ++i) {
        EXPECT_FALSE(controller->handle({KeyKind::Backspace, 0, 0}));
    }
    expectFeedback("frontened", "frontened", 1);

    controller->reset();
    document("");
    rawEnter("backened");
    document("backened");
    controller->reset();
    document("");
    type("n");
    expectFeedback("backened", "backened", 0);
    expectFeedback("frontened", "frontened", 1);
}


TEST_P(LearningEditControllerRegression, RawEnglishForwardAndMixedEdgeDeletionRecordsFeedback) {
    document("left", "right");
    rawEnter("frontened");
    document("leftfrontened", "right");
    document("left", "frontenedright");
    EXPECT_FALSE(controller->handle({KeyKind::DeleteForward, 0, 0}));
    document("left", "rontenedright");
    // Move to the end and remove the other edge; tracking must use the
    // remaining text, not restore a letter the application already removed.
    document("leftrontened", "right");
    EXPECT_FALSE(controller->handle({KeyKind::Backspace, 0, 0}));
    document("leftrontene", "right");
    std::string remaining = "rontene";
    document("left", remaining + "right");
    while (!remaining.empty()) {
        EXPECT_FALSE(controller->handle({KeyKind::DeleteForward, 0, 0}));
        remaining.erase(0, 1);
        document("left", remaining + "right");
    }
    expectFeedback("frontened", "frontened", 1);
    EXPECT_FALSE(snapshot()->hasPositiveFrequency("rontene", "frontened"));
}

TEST_P(LearningEditControllerRegression, RawEnglishForwardPartialDeletionAndReplacementRemainNeutral) {
    document("");
    rawEnter("frontened");
    document("frontened");
    document("", "frontened");
    EXPECT_FALSE(controller->handle({KeyKind::DeleteForward, 0, 0}));
    document("", "rontened");
    type("n");
    expectFeedback("frontened", "frontened", 0);
    EXPECT_FALSE(snapshot()->hasPositiveFrequency("rontened", "frontened"));

    controller->reset();
    document("");
    rawEnter("backened");
    document("backened");
    document("", "backened");
    EXPECT_FALSE(controller->handle({KeyKind::DeleteForward, 0, 0}));
    document("", "ackened");
    // An unrelated external edit restores an already removed character.
    // It invalidates the edit trajectory rather than making it grow again.
    document("", "backened");
    document("");
    expectFeedback("backened", "backened", 0);
}

TEST_P(LearningEditControllerRegression, RawEnglishWholeSelectionDeletionRecordsFeedback) {
    document("left", "right");
    rawEnter("frontened");
    document("leftfrontened", "right");
    document("left", "frontenedright");
    EXPECT_FALSE(controller->handle({KeyKind::DeleteForward, 0, 0}));
    // The host removes its whole selected word with one ordinary Delete.
    document("left", "right");
    expectFeedback("frontened", "frontened", 1);
}

INSTANTIATE_TEST_SUITE_P(Stores, LearningEditControllerRegression,
                        testing::Values("learning.sqlite3", "learning.lmdb"));

TEST_F(PersonalizationControllerRegression, LongRawEnterPreservesTextWithoutEnglishLearning) {
    const std::string longPinyin = "qingbangwojianchayixiazhegedaimayoumeiyouwentiranhougaosuwo";
    const std::string shortPinyin = "nihaonihaonihaonihaonihaonihaonihaonihaonihao";
    ASSERT_EQ(shortPinyin.size(), 45U);
    ASSERT_EQ(longPinyin.size(), 59U);
    for (const auto &input : {shortPinyin, longPinyin, std::string("gnueabihf"), std::string("can")}) {
        controller->reset();
        type(input);
        ASSERT_TRUE(controller->handle({KeyKind::Enter, 0, 0}));
        EXPECT_EQ(host.committed, input);
        EXPECT_TRUE(controller->page().items.empty());
        EXPECT_TRUE(controller->page().rawInput.empty());
    }
    ASSERT_TRUE(provider->flush());
    controller.reset();
    provider.reset();
    modernime::core::LearningStore reopened(root / "learning.sqlite3");
    ASSERT_TRUE(reopened.openReadOnly());
    const auto state = reopened.snapshot();
    ASSERT_NE(state, nullptr);
    EXPECT_EQ(state->entry(shortPinyin, shortPinyin, "", ""), nullptr);
    EXPECT_EQ(state->entry(longPinyin, longPinyin, "", ""), nullptr);
    EXPECT_TRUE(state->recallEnglishWords("qin").empty());
    EXPECT_TRUE(state->hasPositiveFrequency("gnueabihf", "gnueabihf"));
    EXPECT_TRUE(state->hasPositiveFrequency("can", "can"));
}

TEST_F(PersonalizationControllerRegression, CursorMovementNeverLearnsDeletion) {
    commit("nihao", "你好");
    controller->setContext("你好", "");
    controller->setContext("你", "好");
    controller->setContext("", "你好");
    type("n");
    const auto state = snapshot();
    EXPECT_FALSE(state->hasPositiveFrequency("你", "ni"));
    const auto *word = state->entry("你好", "nihao", "", "");
    ASSERT_NE(word, nullptr);
    EXPECT_EQ(word->negativeFeedback, 0);
}

TEST_F(PersonalizationControllerRegression, FullDeletionDiscardsIntermediateSingleCharacter) {
    commit("nihao", "你好");
    controller->setContext("你好", "");
    controller->setContext("你", "");
    EXPECT_FALSE(snapshot()->hasPositiveFrequency("你", "ni"));
    controller->setContext("", "");
    type("s");
    const auto state = snapshot();
    EXPECT_FALSE(state->hasPositiveFrequency("你", "ni"));
    const auto *word = state->entry("你好", "nihao", "", "");
    ASSERT_NE(word, nullptr);
    EXPECT_EQ(word->negativeFeedback, 1);
}

TEST_F(PersonalizationControllerRegression, EmptyWindowJumpAfterCommitDoesNotPunishLearning) {
    // F2（2026-10-24 容错专项实测发现）：提交后宿主首次上报的周边窗口即为空
    // （窗口跳转/空输入框），并非"删光"。真实删除必然先经过非空窗口阶段；
    // 首次观测为空只视为窗口跳转，不得对原词触发负反馈，学习频次正常累积。
    for (int n = 0; n < 3; ++n) {
        commit("nihao", "你好");
        controller->setContext("", "");
    }
    const auto state = snapshot();
    const auto *word = state->entry("你好", "nihao", "", "");
    ASSERT_NE(word, nullptr);
    EXPECT_EQ(word->negativeFeedback, 0);
    EXPECT_GT(word->frequency, 0);
}

TEST_F(PersonalizationControllerRegression, LearnedFuzzyInitialVariantCanReachTopRank) {
    // F1（2026-10-24 容错专项实测发现）：LibIME 模糊解码把"击键形读音"候选
    // （zongwen 输入下的 纵纹 zong'wen）置于 prio=2 组，把"规范读音"候选
    // （中文 zhong'wen）置于 prio=0 组；组间排序不受学习影响，导致经错串
    // 反复选择建立的成熟偏好（boost >= 1.8）永远无法越过一次声母误差。
    // 未学习时保持原排序：中文 不得凭空居首。
    type("zongwen");
    EXPECT_NE(controller->page().items.front().text, "中文");
    controller->reset();
    for (int n = 0; n < 20; ++n) {
        commit("zongwen", "中文");
    }
    type("zongwen");
    EXPECT_EQ(controller->page().items.front().text, "中文");
}

TEST_F(PersonalizationControllerRegression, NormalWordLearningDoesNotPromoteAnotherSpelling) {
    for (int n = 0; n < 7; ++n) {
        commit("shezhi", "设置");
        controller->setContext("", "");
    }
    controller->reset();
    type("shuzi");
    ASSERT_EQ(controller->page().items.front().text, "数字");
    ASSERT_TRUE(controller->handle({KeyKind::Space, 0, 0}));
    EXPECT_EQ(host.committed, "数字");
    EXPECT_TRUE(controller->page().rawInput.empty());

    // Deliberate repeated correction under this spelling still learns.
    controller->setContext("", "");
    for (int n = 0; n < 3; ++n) {
        commit("shuzi", "设置");
        controller->setContext("", "");
    }
    type("shuzi");
    EXPECT_EQ(controller->page().items.front().text, "设置");
}

TEST_F(PersonalizationControllerRegression, OrdinaryFuzzyWordFrequencyRespectsStrongExactContext) {
    for (int n = 0; n < 20; ++n) {
        controller->setContext("", "");
        commit("nide", "你的");
    }
    ASSERT_TRUE(provider->flush());
    for (const auto &context : {"镜子", "杯子", "盒子", "抽屉"}) {
        for (const auto &input : {"lide", "li'de"}) {
            controller->reset();
            controller->setContext(context, "");
            type(input);
            ASSERT_FALSE(controller->page().items.empty());
            EXPECT_EQ(controller->page().items.front().text, "里的") << context << '/' << input;
        }
    }
    ASSERT_TRUE(controller->handle({KeyKind::Space}));
    EXPECT_EQ(host.committed, "里的");
    EXPECT_TRUE(controller->page().rawInput.empty());

    // Deliberately choosing the fuzzy reading in this context still learns,
    // including after the short-lived correction window is reset.
    for (int n = 0; n < 4; ++n) {
        controller->setContext("镜子", "");
        commit("lide", "你的");
    }
    controller->reset();
    controller->setContext("镜子", "");
    type("lide");
    EXPECT_EQ(controller->page().items.front().text, "你的");
}

TEST_F(PersonalizationControllerRegression, ExplicitCandidatePinKeepsIdentityAndSuppression) {
    modernime::pinyin::PinyinProviderOptions options;
    options.candidatePins.push_back({modernime::core::PinyinScheme::Full, "shi", "试", "shi"});
    provider->applyOptions(options);
    type("shi");
    ASSERT_EQ(controller->page().items.front().text, "试");
    ASSERT_TRUE(controller->handle({KeyKind::Space}));
    EXPECT_EQ(host.committed, "试");
    EXPECT_TRUE(controller->page().rawInput.empty());
    controller->reset();
    type("shi");
    ASSERT_TRUE(controller->removeCurrent());
    EXPECT_NE(controller->page().items.front().text, "试") << "pin cannot revive suppressed word";
    options.candidatePins.clear();
    provider->applyOptions(options);
    controller->reset();
    type("shi");
    EXPECT_EQ(controller->page().items.front().text, "是");
}

TEST_F(PersonalizationControllerRegression, ValidEmptyContextReplacesFallbackAfterDeletion) {
    commit("nihao", "你好");
    controller->setContext("你好", "");
    controller->setContext("你", "");
    controller->setContext("", "");
    commit("shijie", "世界");
    const auto state = snapshot();
    ASSERT_NE(state->entry("世界", "shijie", "", ""), nullptr);
    for (const auto &entry : state->entries()) {
        if (entry.phrase == "世界") { EXPECT_TRUE(entry.contextBefore.empty()); }
    }
}

TEST_F(PersonalizationControllerRegression, RetainedSingleCharacterIsConfirmedBeforeNextInputRanking) {
    commit("jieshao", "介绍");
    controller->setContext("绍", "");
    EXPECT_FALSE(snapshot()->hasPositiveFrequency("绍", "shao"));
    type("shao");
    const auto state = snapshot();
    const auto *retained = state->entry("绍", "shao", "", "");
    ASSERT_NE(retained, nullptr);
    EXPECT_EQ(retained->frequency, 3);
    ASSERT_FALSE(controller->page().items.empty());
    EXPECT_EQ(controller->page().items.front().text, "绍");
}

TEST_F(PersonalizationControllerRegression, SensitiveTransitionDiscardsPendingDeletion) {
    commit("hualongdianjing", "画龙点睛");
    controller->setContext("画龙", "");
    controller->setSensitive(true);
    controller->setSensitive(false);
    const auto state = snapshot();
    EXPECT_FALSE(state->hasPositiveFrequency("画龙", "hualong"));
    const auto *word = state->entry("画龙点睛", "hualongdianjing", "", "");
    ASSERT_NE(word, nullptr);
    EXPECT_EQ(word->negativeFeedback, 0);
}

TEST_F(PersonalizationControllerRegression, MiddleCharacterDeletionStillReceivesStrongPromotion) {
    commit("hualongdianjing", "画龙点睛");
    controller->setContext("画龙点", "");
    controller->setContext("画龙", "");
    controller->setContext("龙", "");
    type("long");
    const auto state = snapshot();
    const auto *retained = state->entry("龙", "long", "", "");
    ASSERT_NE(retained, nullptr);
    EXPECT_EQ(retained->frequency, 3);
    ASSERT_FALSE(controller->page().items.empty());
    EXPECT_EQ(controller->page().items.front().text, "龙");
}
TEST_F(PersonalizationControllerRegression, BoundedSurroundingWindowKeepsRealDeletionEvidence) {
    const std::string prefix(32, 'x');
    controller->setContext(prefix, "");
    commit("nihao", "你好");
    controller->setContext(prefix.substr(2) + "你好", "");
    controller->setContext(prefix.substr(1) + "你", "");
    type("ni");
    const auto state = snapshot();
    const auto *retained = state->entry("你", "ni", "", "");
    ASSERT_NE(retained, nullptr);
    EXPECT_EQ(retained->frequency, 3);
}

TEST_F(PersonalizationControllerRegression, UnavailableContextUsesOnlyContinuousCommitFallback) {
    using modernime::fcitx5::ContextAvailability;
    controller->setContext("", "", ContextAvailability::Unavailable);
    commit("ni", "你");
    controller->setContext("", "", ContextAvailability::Unavailable);
    commit("hao", "好");
    auto state = snapshot();
    const auto *word = state->entry("好", "hao", "你", "");
    ASSERT_NE(word, nullptr);
    EXPECT_EQ(word->contextBefore, "你");
    controller->handle({KeyKind::Backspace, 0, 0});
    controller->setContext("", "", ContextAvailability::Unavailable);
    commit("shijie", "世界");
    state = snapshot();
    ASSERT_NE(state->entry("世界", "shijie", "", ""), nullptr);
    for (const auto &entry : state->entries()) {
        if (entry.phrase == "世界") { EXPECT_TRUE(entry.contextBefore.empty()); }
    }
}

TEST_F(PersonalizationControllerRegression, InvalidatedContextDiscardsPendingRemainder) {
    using modernime::fcitx5::ContextAvailability;
    commit("nihao", "你好");
    controller->setContext("你", "");
    controller->setContext("", "", ContextAvailability::Invalidated);
    commit("shijie", "世界");
    const auto state = snapshot();
    EXPECT_FALSE(state->hasPositiveFrequency("你", "ni"));
    ASSERT_NE(state->entry("世界", "shijie", "", ""), nullptr);
    for (const auto &entry : state->entries()) {
        if (entry.phrase == "世界") { EXPECT_TRUE(entry.contextBefore.empty()); }
    }
}

TEST_F(PersonalizationControllerRegression, HostNavigationDoesNotConfirmPendingRemainder) {
    commit("nihao", "你好");
    controller->setContext("你", "");
    EXPECT_FALSE(controller->handle({KeyKind::PreviousClipboardItem, 0, 0}));
    EXPECT_FALSE(snapshot()->hasPositiveFrequency("你", "ni"));
    controller->setContext("另一处", "");
    type("n");
    EXPECT_FALSE(snapshot()->hasPositiveFrequency("你", "ni"));
}

TEST_F(PersonalizationControllerRegression, SensitiveCommitsNeverBecomeNormalFallbackContext) {
    controller->setSensitive(true);
    commit("mima", "密码");
    controller->setSensitive(false);
    commit("shijie", "世界");
    const auto state = snapshot();
    ASSERT_NE(state->entry("世界", "shijie", "", ""), nullptr);
    for (const auto &entry : state->entries()) {
        if (entry.phrase == "世界") { EXPECT_TRUE(entry.contextBefore.empty()); }
    }
}

TEST_F(PersonalizationControllerRegression, SingleAccidentalMultiCharPickDoesNotHijackAndSecondPickPromotes) {
    for (const auto &[input, leader, secondary] : std::vector<std::tuple<std::string, std::string, std::string>>{
             {"ceshi", "测试", "侧室"}, {"wenti", "问题", "文体"}}) {
        SCOPED_TRACE(input);
        controller->reset();
        controller->setContext("", "");
        type(input);
        ASSERT_FALSE(controller->page().items.empty());
        EXPECT_EQ(controller->page().items.front().text, leader);
        controller->reset();
        commit(input, secondary);
        controller->setContext("", "");
        type(input);
        EXPECT_EQ(controller->page().items.front().text, leader) << "1 accidental pick must not hijack " << leader;
        controller->reset();
        commit(input, secondary);
        controller->setContext("", "");
        type(input);
        EXPECT_EQ(controller->page().items.front().text, secondary) << "2 intentional picks promote " << secondary;
    }
}

TEST_F(PersonalizationControllerRegression, QianduanPrefersFrontendOverSystemDictThreeSyllableSplit) {
    controller->setContext("还有，一切设计", "", modernime::fcitx5::ContextAvailability::Valid);
    type("qianduan");
    ASSERT_FALSE(controller->page().items.empty());
    EXPECT_EQ(controller->page().items.front().text, "前端");
    EXPECT_EQ(controller->page().preedit, "qian'duan");
}

TEST_F(PersonalizationControllerRegression, UnavailableContextBackspaceDeletesTriggerNegativeFeedbackForChineseAndEnglish) {
    using modernime::fcitx5::ContextAvailability;
    controller->setContext("", "", ContextAvailability::Unavailable);
    commit("ceshi", "侧室");
    EXPECT_FALSE(controller->handle({KeyKind::Backspace, 0, 0}));
    EXPECT_FALSE(controller->handle({KeyKind::Backspace, 0, 0}));
    auto state = snapshot();
    const auto *zh = state->entry("侧室", "ceshi", "", "");
    ASSERT_NE(zh, nullptr);
    EXPECT_EQ(zh->negativeFeedback, 1);

    controller->reset();
    controller->setContext("", "", ContextAvailability::Unavailable);
    type("frontened");
    ASSERT_TRUE(controller->handle({KeyKind::Enter, 0, 0}));
    for (int i = 0; i < 9; ++i) {
        EXPECT_FALSE(controller->handle({KeyKind::Backspace, 0, 0}));
    }
    state = snapshot();
    const auto *en = state->entry("frontened", "frontened", "", "");
    ASSERT_NE(en, nullptr);
    EXPECT_EQ(en->negativeFeedback, 1);
}

TEST_F(PersonalizationControllerRegression, SingleCharFullBackspaceTriggersNegativeFeedback) {
    controller->setContext("我要", "", modernime::fcitx5::ContextAvailability::Valid);
    commit("gai", "该");
    EXPECT_FALSE(controller->handle({KeyKind::Backspace, 0, 0}));
    controller->setContext("我要", "", modernime::fcitx5::ContextAvailability::Valid);
    const auto state = snapshot();
    const auto *contextEntry = state->entry("该", "gai", "我要", "");
    const auto *feedbackEntry = state->entry("该", "gai", "", "");
    ASSERT_NE(contextEntry, nullptr);
    ASSERT_NE(feedbackEntry, nullptr);
    EXPECT_EQ(feedbackEntry->negativeFeedback, 1);
    EXPECT_LT(state->boostAt("该", "gai", contextEntry->lastSelectedMs), 0.0);
    EXPECT_EQ(state->contextBoost("该", "gai", "我要", "", contextEntry->lastSelectedMs), 0.0);
}

TEST_F(PersonalizationControllerRegression, TypoPinyinRawEnterNeverLearnsAsEnglishWord) {
    controller->setContext("", "");
    for (const auto &typo : {"snaqian", "zhogguo"}) {
        controller->reset();
        type(typo);
        ASSERT_TRUE(controller->handle({KeyKind::Enter, 0, 0}));
        EXPECT_EQ(host.committed, typo);
    }
    const auto state = snapshot();
    EXPECT_EQ(state->entry("snaqian", "snaqian", "", ""), nullptr);
    EXPECT_EQ(state->entry("zhogguo", "zhogguo", "", ""), nullptr);
}

} // namespace
