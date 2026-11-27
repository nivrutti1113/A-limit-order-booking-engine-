#pragma once

#include "types.hpp"
#include "simulator.hpp"
#include <string>
#include <vector>

namespace lob {

struct BacktestMetrics {
    std::string strategy_name;
    double gamma{0.0};
    int64_t latency_ms{1};
    double maker_fee_bps{0.0};
    std::string queue_model;
    
    double total_pnl{0.0};
    double spread_capture_pnl{0.0};
    double inventory_pnl{0.0};
    double total_fees{0.0};
    double sharpe_ratio{0.0};
    double max_drawdown{0.0};
    Qty final_inventory{0};
    double max_abs_inventory{0.0};
    double mean_abs_inventory{0.0};
    
    size_t total_quotes_sent{0};
    size_t total_fills_count{0};
    double fill_rate{0.0};
    double avg_quote_lifetime_ms{0.0};
    
    double avg_adverse_selection_1s_bps{0.0};
    double avg_adverse_selection_10s_bps{0.0};
};

struct WalkForwardWindowResult {
    int window_index{0};
    Timestamp train_start_ts{0};
    Timestamp train_end_ts{0};
    Timestamp test_start_ts{0};
    Timestamp test_end_ts{0};
    double calibrated_A{0.0};
    double calibrated_k{0.0};
    double out_of_sample_pnl{0.0};
    double out_of_sample_sharpe{0.0};
    double max_drawdown{0.0};
    size_t fills_count{0};
    bool is_profitable{false};
};

class MetricsExporter {
public:
    static bool export_metrics_summary(const std::string& filepath, const std::vector<BacktestMetrics>& metrics);
    static bool export_walk_forward(const std::string& filepath, const std::vector<WalkForwardWindowResult>& results);
    static bool export_snapshots(const std::string& filepath, const std::vector<SimSnapshot>& snapshots);
    static bool export_fills(const std::string& filepath, const std::vector<SimulatedFill>& fills);
};

} // namespace lob
