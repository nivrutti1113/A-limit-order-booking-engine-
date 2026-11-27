#include <gtest/gtest.h>
#include "lob/avellaneda_stoikov.hpp"
#include "lob/order_book.hpp"

using namespace lob;

class StrategyTest : public ::testing::Test {
protected:
    void SetUp() override {
        // Build sample book with Bids at 100, Asks at 102 (Mid = 101.0, Spread = 2 ticks)
        book.add_limit(1, Side::Buy, 100, 10, 1'000'000);
        book.add_limit(2, Side::Buy, 99, 20, 1'000'000);
        book.add_limit(3, Side::Sell, 102, 10, 1'000'000);
        book.add_limit(4, Side::Sell, 103, 20, 1'000'000);
    }

    OrderBook book;
};

TEST_F(StrategyTest, AvellanedaStoikovInventorySkew) {
    ASParams params;
    params.gamma = 0.1;
    params.k = 1.5;
    params.time_horizon_s = 100.0;
    params.max_inventory = 10;
    params.quote_size = 1;

    AvellanedaStoikovStrategy strat(params);
    strat.on_order_book(book, 1'000'000);

    // Case 1: Neutral inventory (q = 0)
    auto quotes_neutral = strat.compute_quotes(book, 1'000'000);
    ASSERT_TRUE(quotes_neutral.has_value());
    EXPECT_TRUE(quotes_neutral->has_bid);
    EXPECT_TRUE(quotes_neutral->has_ask);
    Price neutral_bid = quotes_neutral->bid_price;
    Price neutral_ask = quotes_neutral->ask_price;

    // Case 2: Long inventory (q = 5 lots) -> reservation price drops -> quotes skew lower
    Fill buy_fill{100, 1, 100, 5, 2'000'000, Side::Sell}; // maker buy fill
    strat.on_fill(buy_fill, 2'000'000);
    EXPECT_EQ(strat.inventory(), 5);

    auto quotes_long = strat.compute_quotes(book, 2'000'000);
    ASSERT_TRUE(quotes_long.has_value());
    EXPECT_LE(quotes_long->bid_price, neutral_bid);
    EXPECT_LE(quotes_long->ask_price, neutral_ask);

    // Case 3: Short inventory (sell 10 lots -> q = -5 lots) -> reservation price rises
    Fill sell_fill{101, 2, 102, 10, 3'000'000, Side::Buy}; // maker sell fill
    strat.on_fill(sell_fill, 3'000'000);
    EXPECT_EQ(strat.inventory(), -5);

    auto quotes_short = strat.compute_quotes(book, 3'000'000);
    ASSERT_TRUE(quotes_short.has_value());
    EXPECT_GE(quotes_short->bid_price, neutral_bid);
    EXPECT_GE(quotes_short->ask_price, neutral_ask);
}

TEST_F(StrategyTest, HardInventoryLimits) {
    ASParams params;
    params.max_inventory = 5;
    AvellanedaStoikovStrategy strat(params);
    strat.on_order_book(book, 1'000'000);

    // Fill +5 lots -> reaches max inventory
    Fill buy_fill{100, 1, 100, 5, 2'000'000, Side::Sell};
    strat.on_fill(buy_fill, 2'000'000);
    EXPECT_EQ(strat.inventory(), 5);

    auto quotes = strat.compute_quotes(book, 2'000'000);
    ASSERT_TRUE(quotes.has_value());
    // Should suppress bids to avoid accumulating more inventory
    EXPECT_FALSE(quotes->has_bid);
    EXPECT_TRUE(quotes->has_ask);
    EXPECT_GT(strat.inventory_limit_binds(), 0u);
}

TEST_F(StrategyTest, DrawdownKillSwitch) {
    ASParams params;
    params.max_drawdown_limit = 10.0; // $10 max drawdown
    params.tick_size = 1.0;
    AvellanedaStoikovStrategy strat(params);

    strat.on_order_book(book, 1'000'000);

    // Buy 10 lots at $100 -> cash = -1000, inv = 10
    Fill buy_fill{100, 1, 100, 10, 2'000'000, Side::Sell};
    strat.on_fill(buy_fill, 2'000'000);

    // Market moves severely against us: book crashes from mid 101 to mid 80!
    OrderBook crashed_book;
    crashed_book.add_limit(10, Side::Buy, 79, 10, 3'000'000);
    crashed_book.add_limit(11, Side::Sell, 81, 10, 3'000'000);

    // Loss = 10 lots * ($80 - $100) = -$200, well exceeding $10 limit!
    strat.on_order_book(crashed_book, 3'000'000);

    EXPECT_TRUE(strat.is_kill_switch_active());
    auto quotes = strat.compute_quotes(crashed_book, 3'000'000);
    EXPECT_FALSE(quotes.has_value());
    EXPECT_GT(strat.drawdown_limit_binds(), 0u);
}

TEST_F(StrategyTest, BaselinesBehavior) {
    // Baseline 1: Symmetric fixed spread
    FixedSpreadParams fparams;
    fparams.half_spread_ticks = 2;
    SymmetricFixedSpreadStrategy fixed_strat(fparams);

    auto quotes1 = fixed_strat.compute_quotes(book, 1'000'000);
    ASSERT_TRUE(quotes1.has_value());
    EXPECT_EQ(quotes1->bid_price, 99);  // mid 101 - 2
    EXPECT_EQ(quotes1->ask_price, 103); // mid 101 + 2

    // Baseline 2: Linear skew
    LinearSkewParams sparams;
    sparams.half_spread_ticks = 2;
    sparams.skew_coefficient_ticks = 1.0;
    LinearInventorySkewStrategy skew_strat(sparams);

    // Fill +2 lots -> r = 101 - 1.0 * 2 = 99
    Fill buy_fill{100, 1, 100, 2, 2'000'000, Side::Sell};
    skew_strat.on_fill(buy_fill, 2'000'000);
    auto quotes2 = skew_strat.compute_quotes(book, 2'000'000);
    ASSERT_TRUE(quotes2.has_value());
    EXPECT_EQ(quotes2->bid_price, 97);  // 99 - 2
    EXPECT_EQ(quotes2->ask_price, 101); // raw_ask 101, min_ask = best_bid + 1 = 101

    // Baseline 3: Do nothing
    DoNothingStrategy nothing_strat;
    EXPECT_FALSE(nothing_strat.compute_quotes(book, 1'000'000).has_value());
}
