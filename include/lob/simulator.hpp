#pragma once

#include "types.hpp"
#include "order_book.hpp"
#include "event.hpp"
#include "strategy.hpp"
#include <deque>
#include <functional>
#include <memory>
#include <vector>

namespace lob {

enum class CancelAttribution : uint8_t {
    Pessimistic, // Cancels happen behind you in the queue (worst-case fill rate)
    Proportional // Cancels reduce queue ahead proportionally
};

struct SimulationConfig {
    Timestamp latency_ns{1'000'000};       // One-way latency: 1 ms default (also 5 ms, 20 ms)
    double maker_fee_bps{0.0};             // Maker fee in bps (e.g. 0.0, -1.0 for rebate, 1.0 fee)
    double taker_fee_bps{5.0};             // Taker fee in bps
    CancelAttribution cancel_attribution{CancelAttribution::Pessimistic};
    double tick_size{0.01};                // Real price unit per tick
    double lot_size{0.001};                // Real quantity unit per lot
    Timestamp record_interval_ns{1'000'000'000}; // Record state every 1 second (1B ns)
};

struct SimulatedFill {
    Timestamp timestamp{0};
    Side side{Side::Buy};
    Price price{0};
    Qty qty{0};
    double fee{0.0};
    double mid_at_fill{0.0};
    double mid_plus_1s{0.0};
    double mid_plus_10s{0.0};
};

struct SimSnapshot {
    Timestamp timestamp{0};
    double mid{0.0};
    Qty inventory{0};
    double cash{0.0};
    double mtm_pnl{0.0};
    double total_fees{0.0};
    double spread_capture_pnl{0.0};
    double inventory_pnl{0.0};
};

struct SimulationResults {
    std::string strategy_name;
    SimulationConfig config;
    std::vector<SimSnapshot> snapshots;
    std::vector<SimulatedFill> fills;
    double total_pnl{0.0};
    double final_cash{0.0};
    Qty final_inventory{0};
    double total_fees{0.0};
    double spread_capture_pnl{0.0};
    double inventory_pnl{0.0};
    size_t total_quotes_sent{0};
    size_t total_fills_count{0};
    double fill_rate{0.0};
    double max_drawdown{0.0};
    double max_abs_inventory{0.0};
    double mean_abs_inventory{0.0};
    double avg_adverse_selection_1s_bps{0.0};
    double avg_adverse_selection_10s_bps{0.0};
    double sharpe_ratio{0.0};
};

class Simulator {
public:
    explicit Simulator(SimulationConfig config = {});

    void run(IStrategy& strategy, const std::vector<MarketEvent>& events);
    [[nodiscard]] const SimulationResults& results() const noexcept { return results_; }

private:
    struct RestingOrder {
        OrderId id{0};
        Side side{Side::Buy};
        Price price{0};
        Qty qty{0};
        Qty qty_ahead{0};
        bool active{false};
        Timestamp placed_ts{0};
    };

    struct PendingQuote {
        Timestamp arrival_ts{0};
        QuoteIntent intent;
    };

    void process_pending_quotes(Timestamp current_ts, IStrategy& strategy);
    void handle_market_trade(const TradeEvent& trade, IStrategy& strategy);
    void handle_depth_delta(const DepthDeltaEvent& delta);
    void handle_snapshot(const SnapshotEvent& snap);
    void execute_fill(RestingOrder& order, Price fill_price, Qty fill_qty, Timestamp ts, IStrategy& strategy);
    void record_snapshot_if_due(Timestamp ts);
    void resolve_future_adverse_selection(Timestamp current_ts);

    SimulationConfig config_;
    OrderBook book_;
    SimulationResults results_;

    RestingOrder bid_quote_;
    RestingOrder ask_quote_;
    std::deque<PendingQuote> pending_quotes_;

    OrderId next_own_order_id_{100'000'000};
    Qty inventory_{0};
    double cash_{0.0};
    double total_fees_{0.0};
    double spread_capture_pnl_{0.0};
    double inventory_pnl_{0.0};
    double prev_mid_{0.0};
    Timestamp last_snapshot_ts_{0};

    struct PendingAdverseCheck {
        size_t fill_index{0};
        Timestamp target_1s_ts{0};
        Timestamp target_10s_ts{0};
        bool resolved_1s{false};
        bool resolved_10s{false};
    };
    std::deque<PendingAdverseCheck> pending_adverse_;
};

} // namespace lob
