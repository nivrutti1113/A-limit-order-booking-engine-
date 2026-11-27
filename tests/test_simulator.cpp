#include <gtest/gtest.h>
#include "lob/simulator.hpp"
#include <vector>

using namespace lob;

// Dummy Strategy for testing simulator mechanics
class MockStrategy : public IStrategy {
public:
    void on_order_book(const OrderBook&, Timestamp) override {}
    void on_market_trade(const TradeEvent&, Timestamp) override {}
    void on_fill(const Fill& fill, Timestamp) override {
        fills_received.push_back(fill);
    }

    std::optional<QuoteIntent> compute_quotes(const OrderBook&, Timestamp) override {
        if (quote_override.has_value()) {
            return quote_override;
        }
        return std::nullopt;
    }

    void reset() override {
        fills_received.clear();
        // Keep quote_override intact across reset() in unit test harness
    }

    std::string name() const override { return "MockStrategy"; }

    std::optional<QuoteIntent> quote_override;
    std::vector<Fill> fills_received;
};

TEST(SimulatorTest, QueuePositionAndFillLogic) {
    SimulationConfig config;
    config.latency_ns = 1'000'000; // 1 ms
    config.cancel_attribution = CancelAttribution::Pessimistic;

    Simulator sim(config);
    MockStrategy strat;

    // Snapshot: Bids 100x50, Asks 105x50
    SnapshotEvent snap;
    snap.timestamp = 1'000'000'000LL;
    snap.bids.push_back(LevelDepth{100, 50, 1});
    snap.asks.push_back(LevelDepth{105, 50, 1});

    // Strategy wants to quote Bid 100x10 (joins back of queue with 50 lots ahead)
    QuoteIntent qi;
    qi.has_bid = true;
    qi.bid_price = 100;
    qi.bid_qty = 10;
    strat.quote_override = qi;

    // Event 1: Snapshot at T=1.0s (strategy quote requested, will arrive at T=1.001s)
    // Event 2: Trade at T=1.0005s (before quote arrival): trade at 100 for 20 lots -> quote not arrived yet, no fill
    // Event 3: Trade at T=1.002s (after arrival): trade at 100 for 40 lots (consumes 40 of 50 ahead, remaining ahead = 10)
    // Event 4: Trade at T=1.003s: trade at 100 for 15 lots (consumes remaining 10 ahead, fills 5 of our order!)
    std::vector<MarketEvent> events;
    events.push_back(snap);
    events.push_back(TradeEvent{1'000'500'000LL, 100, 20, Side::Sell});
    events.push_back(TradeEvent{1'002'000'000LL, 100, 40, Side::Sell});
    events.push_back(TradeEvent{1'003'000'000LL, 100, 15, Side::Sell});

    sim.run(strat, events);
    const auto& res = sim.results();

    ASSERT_EQ(res.total_fills_count, 1u);
    EXPECT_EQ(res.fills[0].qty, 5);
    EXPECT_EQ(res.fills[0].price, 100);
    EXPECT_EQ(res.final_inventory, 5);
    EXPECT_DOUBLE_EQ(res.final_cash, -5.0); // 5 lots * 100 ticks * 0.01 tick_size = -5.0
}

TEST(SimulatorTest, ProportionalCancelAttribution) {
    SimulationConfig config;
    config.latency_ns = 0; // zero latency for immediate queue capture
    config.cancel_attribution = CancelAttribution::Proportional;

    Simulator sim(config);
    MockStrategy strat;

    SnapshotEvent snap;
    snap.timestamp = 1'000'000'000LL;
    snap.bids.push_back(LevelDepth{100, 100, 1}); // 100 lots ahead
    snap.asks.push_back(LevelDepth{105, 50, 1});

    QuoteIntent qi;
    qi.has_bid = true;
    qi.bid_price = 100;
    qi.bid_qty = 10;
    strat.quote_override = qi;

    // Depth reduction: level drops from 100 to 50 (50% cancelled)
    // Proportional attribution should reduce qty_ahead from 100 to 50!
    // Then trade of 60 lots should consume 50 ahead and fill our 10 lots!
    std::vector<MarketEvent> events;
    events.push_back(snap);
    events.push_back(DepthDeltaEvent{1'001'000'000LL, Side::Buy, 100, 50});
    events.push_back(TradeEvent{1'002'000'000LL, 100, 60, Side::Sell});

    sim.run(strat, events);
    const auto& res = sim.results();

    ASSERT_EQ(res.total_fills_count, 1u);
    EXPECT_EQ(res.fills[0].qty, 10);
    EXPECT_EQ(res.final_inventory, 10);
}

TEST(SimulatorTest, FeeRebateAndCostHandling) {
    // Test with +1 bp rebate (maker_fee_bps = -1.0)
    SimulationConfig config;
    config.latency_ns = 0;
    config.maker_fee_bps = -1.0; // 1 bp rebate earned on every maker fill
    config.tick_size = 1.0;

    Simulator sim(config);
    MockStrategy strat;

    SnapshotEvent snap;
    snap.timestamp = 1'000'000'000LL;
    snap.bids.push_back(LevelDepth{99, 10, 1});
    snap.asks.push_back(LevelDepth{105, 10, 1});

    QuoteIntent qi;
    qi.has_bid = true;
    qi.bid_price = 100;
    qi.bid_qty = 100; // 100 lots at $100 = $10,000 notional
    strat.quote_override = qi;

    std::vector<MarketEvent> events;
    events.push_back(snap);
    events.push_back(TradeEvent{1'001'000'000LL, 100, 100, Side::Sell});

    sim.run(strat, events);
    const auto& res = sim.results();

    ASSERT_EQ(res.total_fills_count, 1u);
    // Notional = 100 * 100 = 10,000. Fee at -1 bp = -1.0 (rebate earned)
    EXPECT_DOUBLE_EQ(res.total_fees, -1.0);
}
