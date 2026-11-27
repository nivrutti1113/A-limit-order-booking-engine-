#include "lob/metrics.hpp"
#include <fstream>
#include <iomanip>
#include <iostream>

namespace lob {

bool MetricsExporter::export_metrics_summary(const std::string& filepath, const std::vector<BacktestMetrics>& metrics) {
    std::ofstream out(filepath);
    if (!out.is_open()) {
        std::cerr << "Failed to open " << filepath << " for writing\n";
        return false;
    }

    out << "strategy_name,gamma,latency_ms,maker_fee_bps,queue_model,"
        << "total_pnl,spread_capture_pnl,inventory_pnl,total_fees,sharpe_ratio,"
        << "max_drawdown,final_inventory,max_abs_inventory,mean_abs_inventory,"
        << "total_quotes_sent,total_fills_count,fill_rate,avg_quote_lifetime_ms,"
        << "adverse_selection_1s_bps,adverse_selection_10s_bps\n";

    for (const auto& m : metrics) {
        out << m.strategy_name << ","
            << m.gamma << ","
            << m.latency_ms << ","
            << m.maker_fee_bps << ","
            << m.queue_model << ","
            << std::fixed << std::setprecision(4)
            << m.total_pnl << ","
            << m.spread_capture_pnl << ","
            << m.inventory_pnl << ","
            << m.total_fees << ","
            << m.sharpe_ratio << ","
            << m.max_drawdown << ","
            << m.final_inventory << ","
            << m.max_abs_inventory << ","
            << m.mean_abs_inventory << ","
            << m.total_quotes_sent << ","
            << m.total_fills_count << ","
            << std::setprecision(6) << m.fill_rate << ","
            << m.avg_quote_lifetime_ms << ","
            << m.avg_adverse_selection_1s_bps << ","
            << m.avg_adverse_selection_10s_bps << "\n";
    }

    return true;
}

bool MetricsExporter::export_walk_forward(const std::string& filepath, const std::vector<WalkForwardWindowResult>& results) {
    std::ofstream out(filepath);
    if (!out.is_open()) return false;

    out << "window_index,train_start_ts,train_end_ts,test_start_ts,test_end_ts,"
        << "calibrated_A,calibrated_k,out_of_sample_pnl,out_of_sample_sharpe,"
        << "max_drawdown,fills_count,is_profitable\n";

    for (const auto& r : results) {
        out << r.window_index << ","
            << r.train_start_ts << ","
            << r.train_end_ts << ","
            << r.test_start_ts << ","
            << r.test_end_ts << ","
            << std::fixed << std::setprecision(4)
            << r.calibrated_A << ","
            << r.calibrated_k << ","
            << r.out_of_sample_pnl << ","
            << r.out_of_sample_sharpe << ","
            << r.max_drawdown << ","
            << r.fills_count << ","
            << (r.is_profitable ? 1 : 0) << "\n";
    }

    return true;
}

bool MetricsExporter::export_snapshots(const std::string& filepath, const std::vector<SimSnapshot>& snapshots) {
    std::ofstream out(filepath);
    if (!out.is_open()) return false;

    out << "timestamp,mid,inventory,cash,mtm_pnl,total_fees,spread_capture_pnl,inventory_pnl\n";
    for (const auto& s : snapshots) {
        out << s.timestamp << ","
            << std::fixed << std::setprecision(4)
            << s.mid << ","
            << s.inventory << ","
            << s.cash << ","
            << s.mtm_pnl << ","
            << s.total_fees << ","
            << s.spread_capture_pnl << ","
            << s.inventory_pnl << "\n";
    }
    return true;
}

bool MetricsExporter::export_fills(const std::string& filepath, const std::vector<SimulatedFill>& fills) {
    std::ofstream out(filepath);
    if (!out.is_open()) return false;

    out << "timestamp,side,price,qty,fee,mid_at_fill,mid_plus_1s,mid_plus_10s\n";
    for (const auto& f : fills) {
        out << f.timestamp << ","
            << (f.side == Side::Buy ? "BUY" : "SELL") << ","
            << f.price << ","
            << f.qty << ","
            << std::fixed << std::setprecision(6)
            << f.fee << ","
            << f.mid_at_fill << ","
            << f.mid_plus_1s << ","
            << f.mid_plus_10s << "\n";
    }
    return true;
}

} // namespace lob
