/**
 * @file test_monitor.cpp
 * @brief Monitor オブジェクト（monitor）のコンポーネントテスト（UT-MON-01〜03）
 *
 * @par テスト対象
 * app_main/monitor.h の monitor_init・monitor_select・monitor_clear・monitor_read・monitor_kind_name。
 *
 * @par 共通の前提条件
 * ディジタル信号・アナログ信号・変数を 1 つずつ持つ、テスト用の一覧を使う。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <string>

#include "monitor.h"

namespace {

/** @brief 値を読む先 */
struct Source {
    bool gate;   ///< ディジタル信号
    float volt;  ///< アナログ信号
    int count;   ///< 変数
};

/** @brief テスト用の一覧 */
const MonitorSignal kSignals[] = {
    {"gate", "-", MONITOR_DIGITAL,
     [](const void *s) { return static_cast<const Source *>(s)->gate ? 1.0 : 0.0; }},
    {"volt", "V", MONITOR_ANALOG,
     [](const void *s) { return static_cast<double>(static_cast<const Source *>(s)->volt); }},
    {"count", "回", MONITOR_VARIABLE,
     [](const void *s) { return static_cast<double>(static_cast<const Source *>(s)->count); }},
};

/** @brief 2 つまで選べる Monitor と、値を読む先 */
class MonitorTest : public ::testing::Test {
protected:
    /** @brief 一覧を登録する */
    void SetUp() override { monitor_init(&m_, kSignals, 3U, &source_, 2U); }

    /**
     * @brief 信号を選ぶ
     * @param names 名前の一覧
     * @return 結果（断った名前は bad_ に残る）
     */
    MonitorResult Select(const std::string &names)
    {
        const char *bad = nullptr;
        size_t len = 0U;
        const MonitorResult r = monitor_select(&m_, names.c_str(), &bad, &len);
        bad_.assign(bad, len);
        return r;
    }

    Source source_{true, 1.5f, 7};  ///< 値を読む先
    Monitor m_{};                   ///< テスト対象
    std::string bad_;               ///< 断った名前
};

/**
 * @test UT-MON-01 選んだ信号の、そのときの値を、選んだ順に読む
 * @par 目的
 * 種類の違う信号を同じ方法で選べ、読むたびに新しい値になることを確認する。
 * @verifies SPEC-PARAM-006 SPEC-PARAM-007
 * @par 技法
 * 同値分割（信号の種類）、状態遷移テスト（なし → 選ぶ → 選び直す → やめる）
 * @par 手順
 * -# 登録した直後の、選んだ数を調べる
 * -# count,gate を選んで読み、元の値を変えてもう一度読む
 * -# volt に選び直して読む
 * -# 選択をやめる
 * @par 期待値
 * - 手順 1・4: 0 個
 * - 手順 2: 7・1、続けて 8・0
 * - 手順 3: 1 個で、1.5
 */
TEST_F(MonitorTest, ReadsSelectedSignalsInOrder)
{
    EXPECT_EQ(m_.count, 0U);
    ASSERT_EQ(Select("count,gate"), MONITOR_OK);
    ASSERT_EQ(m_.count, 2U);
    EXPECT_EQ(monitor_read(&m_, 0U), 7.0);
    EXPECT_EQ(monitor_read(&m_, 1U), 1.0);
    source_.count = 8;
    source_.gate = false;
    EXPECT_EQ(monitor_read(&m_, 0U), 8.0);
    EXPECT_EQ(monitor_read(&m_, 1U), 0.0);

    ASSERT_EQ(Select("volt"), MONITOR_OK);
    ASSERT_EQ(m_.count, 1U);
    EXPECT_EQ(monitor_read(&m_, 0U), 1.5);
    monitor_clear(&m_);
    EXPECT_EQ(m_.count, 0U);
}

/**
 * @test UT-MON-02 選べない指定は、理由と名前を返し、前の選択を変えない
 * @par 目的
 * 誤った指定や多すぎる指定で、見ている信号が途切れないことを確認する。
 * @verifies SPEC-PARAM-007
 * @par 技法
 * 同値分割（断る理由ごと）、境界値分析（上限の 2 個と、次の 3 個。登録できる上限を超えた指定）
 * @par 手順
 * -# volt を選ぶ
 * -# 知らない名前・名前の一部・空の名前・重複・3 個を指定する
 * -# 上限を MONITOR_MAX + 1 にして登録し直す
 * @par 期待値
 * - 手順 2: 断った理由と名前が返り、volt を選んだまま
 * - 手順 3: 上限は MONITOR_MAX になる
 */
TEST_F(MonitorTest, RejectsAndKeepsSelection)
{
    ASSERT_EQ(Select("volt"), MONITOR_OK);
    const struct {
        const char *names;
        MonitorResult result;
        const char *bad;
    } cases[] = {
        {"gate,speed", MONITOR_UNKNOWN, "speed"}, {"gat", MONITOR_UNKNOWN, "gat"},
        {"gate,", MONITOR_UNKNOWN, ""},           {"", MONITOR_UNKNOWN, ""},
        {"gate,gate", MONITOR_DUPLICATE, "gate"}, {"gate,volt,count", MONITOR_TOO_MANY, "count"},
    };
    for (const auto &c : cases) {
        EXPECT_EQ(Select(c.names), c.result) << c.names;
        EXPECT_EQ(bad_, c.bad) << c.names;
        ASSERT_EQ(m_.count, 1U) << c.names;
        EXPECT_EQ(monitor_read(&m_, 0U), 1.5) << c.names;
    }
    monitor_init(&m_, kSignals, 3U, &source_, MONITOR_MAX + 1U);
    EXPECT_EQ(m_.limit, static_cast<size_t>(MONITOR_MAX));
}

/**
 * @test UT-MON-03 信号の種類の名前
 * @par 目的
 * 波形表示ツールが種類を見分ける名前が、種類ごとに決まっていることを確認する。
 * @verifies SPEC-PARAM-006
 * @par 技法
 * 同値分割（3 つの種類）
 * @par 手順
 * -# 3 つの種類の名前を調べる
 * @par 期待値
 * - digital・analog・variable
 */
TEST(MonitorKindTest, HasNames)
{
    EXPECT_STREQ(monitor_kind_name(MONITOR_DIGITAL), "digital");
    EXPECT_STREQ(monitor_kind_name(MONITOR_ANALOG), "analog");
    EXPECT_STREQ(monitor_kind_name(MONITOR_VARIABLE), "variable");
}

}  // namespace
