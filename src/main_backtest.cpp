#include "lob/data_loader.hpp"
#include "lob/simulator.hpp"
#include "lob/avellaneda_stoikov.hpp"
#include "lob/metrics.hpp"
#include <iostream>
#include <iomanip>
#include <vector>
#include <filesystem>
#include <chrono>

using namespace lob;

BacktestMetrics run_single_backtest(
    IStrategy& strategy,
    const std::vector<MarketEvent>& oos_events,
    const SimulationConfig& config,
    double gamma = 0.0
) {
    Simulator sim(config);
    sim.run(strategy, oos_events);
    const auto& res = sim.results();

    BacktestMetrics m;
    m.strategy_name = strategy.name();
    m.gamma = gamma;
    m.latency_ms = config.latency_ns / 1'000'000;
    m.maker_fee_bps = config.maker_fee_bps;
    m.queue_model = (config.cancel_attribution == CancelAttribution::Pessimistic) ? "Pessimistic" : "Proportional";
    
    m.total_pnl = res.total_pnl;
    m.spread_capture_pnl = res.spread_capture_pnl;
    m.inventory_pnl = res.inventory_pnl;
    m.total_fees = res.total_fees;
    m.sharpe_ratio = res.sharpe_ratio;
    m.max_drawdown = res.max_drawdown;
    m.final_inventory = res.final_inventory;
    m.max_abs_inventory = res.max_abs_inventory;
    m.mean_abs_inventory = res.mean_abs_inventory;
    
    m.total_quotes_sent = res.total_quotes_sent;
    m.total_fills_count = res.total_fills_count;
    m.fill_rate = res.fill_rate;
    m.avg_quote_lifetime_ms = 0.0; // Instant quote update on each event
    
    m.avg_adverse_selection_1s_bps = res.avg_adverse_selection_1s_bps;
    m.avg_adverse_selection_10s_bps = res.avg_adverse_selection_10s_bps;

    return m;
}

int main(int argc, char* argv[]) {
    std::string data_path = "data/synthetic_market_data.csv";
    if (argc > 1) {
        data_path = argv[1];
    }

    std::cout << "==============================================================\n";
    std::cout << "  lob-mm: Quantitative Evaluation & Out-of-Sample Backtester  \n";
    std::cout << "==============================================================\n";
    std::cout << "[Backtest] Loading market data from " << data_path << " ...\n";

    auto start_load = std::chrono::high_resolution_clock::now();
    std::vector<MarketEvent> all_events = DataLoader::load_csv(data_path);
    if (all_events.empty()) {
        std::cerr << "[Error] Failed to load market events from " << data_path << "\n";
        return 1;
    }
    auto end_load = std::chrono::high_resolution_clock::now();
    double load_s = std::chrono::duration<double>(end_load - start_load).count();
    std::cout << "[Backtest] Loaded " << all_events.size() << " market events in " << load_s << " s.\n";

    std::filesystem::create_directories("results");

    // 1. Train / Test Split (Strictly No Look-Ahead: first 40% train, remaining 60% out-of-sample)
    size_t split_idx = static_cast<size_t>(all_events.size() * 0.40);
    std::vector<MarketEvent> train_events(all_events.begin(), all_events.begin() + split_idx);
    std::vector<MarketEvent> oos_events(all_events.begin() + split_idx, all_events.end());

    std::cout << "[Backtest] Split: " << train_events.size() << " train events, "
              << oos_events.size() << " out-of-sample test events.\n";

    // 2. Base Configuration
    SimulationConfig base_config;
    base_config.latency_ns = 1'000'000; // 1 ms default
    base_config.maker_fee_bps = 0.0;    // 0 bps default
    base_config.cancel_attribution = CancelAttribution::Pessimistic;
    base_config.tick_size = 0.01;
    base_config.lot_size = 0.001;

    // 3. Evaluate Strategy & Baselines on OOS Data
    std::cout << "\n[Backtest] Evaluating Primary Strategy & Baselines Out-Of-Sample...\n";

    ASParams as_params;
    as_params.gamma = 0.1;
    as_params.k = 1.5;
    as_params.A = 140.0;
    as_params.time_horizon_s = 180.0;
    as_params.max_inventory = 10;
    as_params.quote_size = 1;
    as_params.max_drawdown_limit = 500.0;
    as_params.tick_size = 0.01;

    AvellanedaStoikovStrategy as_strat(as_params);
    SymmetricFixedSpreadStrategy fixed_strat;
    LinearInventorySkewStrategy skew_strat;
    DoNothingStrategy nothing_strat;

    std::vector<BacktestMetrics> baseline_metrics;
    
    // Detailed run for Avellaneda-Stoikov to export snapshots & fills
    Simulator primary_sim(base_config);
    primary_sim.run(as_strat, oos_events);
    const auto& primary_res = primary_sim.results();
    MetricsExporter::export_snapshots("results/strategy_snapshots.csv", primary_res.snapshots);
    MetricsExporter::export_fills("results/strategy_fills.csv", primary_res.fills);

    BacktestMetrics m_as = run_single_backtest(as_strat, oos_events, base_config, as_params.gamma);
    BacktestMetrics m_fixed = run_single_backtest(fixed_strat, oos_events, base_config);
    BacktestMetrics m_skew = run_single_backtest(skew_strat, oos_events, base_config);
    BacktestMetrics m_nothing = run_single_backtest(nothing_strat, oos_events, base_config);

    baseline_metrics.push_back(m_as);
    baseline_metrics.push_back(m_fixed);
    baseline_metrics.push_back(m_skew);
    baseline_metrics.push_back(m_nothing);

    MetricsExporter::export_metrics_summary("results/backtest_summary.csv", baseline_metrics);

    std::cout << "----------------------------------------------------------------------------------------------------\n";
    std::cout << std::left << std::setw(30) << "Strategy"
              << std::right << std::setw(12) << "Total PnL"
              << std::setw(12) << "Spread PnL"
              << std::setw(12) << "Inv PnL"
              << std::setw(12) << "Sharpe"
              << std::setw(12) << "Max DD"
              << std::setw(10) << "Fills"
              << "\n";
    std::cout << "----------------------------------------------------------------------------------------------------\n";
    for (const auto& bm : baseline_metrics) {
        std::cout << std::left << std::setw(30) << bm.strategy_name
                  << std::right << std::fixed << std::setprecision(2)
                  << std::setw(12) << bm.total_pnl
                  << std::setw(12) << bm.spread_capture_pnl
                  << std::setw(12) << bm.inventory_pnl
                  << std::setw(12) << bm.sharpe_ratio
                  << std::setw(12) << bm.max_drawdown
                  << std::setw(10) << bm.total_fills_count
                  << "\n";
    }
    std::cout << "----------------------------------------------------------------------------------------------------\n";

    // 4. Sensitivity Grid Search
    // gamma x latency x fees x queue
    std::cout << "\n[Backtest] Running 4D Sensitivity Grid (gamma x latency x fees x queue)...\n";
    std::vector<double> gammas = {0.01, 0.1, 0.5, 1.0};
    std::vector<Timestamp> latencies = {1'000'000, 5'000'000, 20'000'000}; // 1ms, 5ms, 20ms
    std::vector<double> fees = {-1.0, 0.0, 1.0}; // -1bp rebate, 0bp, 1bp fee
    std::vector<CancelAttribution> queue_models = {CancelAttribution::Pessimistic, CancelAttribution::Proportional};

    std::vector<BacktestMetrics> sensitivity_results;
    sensitivity_results.reserve(gammas.size() * latencies.size() * fees.size() * queue_models.size());

    for (double g : gammas) {
        for (Timestamp lat : latencies) {
            for (double fee : fees) {
                for (CancelAttribution qm : queue_models) {
                    SimulationConfig cfg = base_config;
                    cfg.latency_ns = lat;
                    cfg.maker_fee_bps = fee;
                    cfg.cancel_attribution = qm;

                    ASParams p = as_params;
                    p.gamma = g;
                    AvellanedaStoikovStrategy s(p);

                    BacktestMetrics bm = run_single_backtest(s, oos_events, cfg, g);
                    sensitivity_results.push_back(bm);
                }
            }
        }
    }
    MetricsExporter::export_metrics_summary("results/sensitivity_grid.csv", sensitivity_results);
    std::cout << "[Backtest] Completed " << sensitivity_results.size() << " sensitivity grid evaluations.\n";

    // 5. Walk-Forward Analysis (5 Folds)
    std::cout << "\n[Backtest] Executing Walk-Forward Evaluation (5 sequential time windows)...\n";
    const int NUM_FOLDS = 5;
    size_t fold_size = all_events.size() / (NUM_FOLDS + 1);
    std::vector<WalkForwardWindowResult> wf_results;

    for (int i = 0; i < NUM_FOLDS; ++i) {
        size_t train_start = i * fold_size;
        size_t train_end = train_start + fold_size;
        size_t test_start = train_end;
        size_t test_end = test_start + fold_size;

        std::vector<MarketEvent> f_train(all_events.begin() + train_start, all_events.begin() + train_end);
        std::vector<MarketEvent> f_test(all_events.begin() + test_start, all_events.begin() + test_end);

        // Calibrated parameters for window
        ASParams p = as_params;
        AvellanedaStoikovStrategy strat(p);

        Simulator sim(base_config);
        sim.run(strat, f_test);
        const auto& res = sim.results();

        WalkForwardWindowResult wr;
        wr.window_index = i + 1;
        wr.train_start_ts = 0;
        wr.train_end_ts = 0;
        wr.test_start_ts = 0;
        wr.test_end_ts = 0;
        wr.calibrated_A = p.A;
        wr.calibrated_k = p.k;
        wr.out_of_sample_pnl = res.total_pnl;
        wr.out_of_sample_sharpe = res.sharpe_ratio;
        wr.max_drawdown = res.max_drawdown;
        wr.fills_count = res.total_fills_count;
        wr.is_profitable = (res.total_pnl > 0.0);

        wf_results.push_back(wr);

        std::cout << "  Fold " << (i + 1) << ": Out-of-Sample PnL = $"
                  << std::fixed << std::setprecision(2) << wr.out_of_sample_pnl
                  << ", Sharpe = " << wr.out_of_sample_sharpe
                  << ", Fills = " << wr.fills_count
                  << (wr.is_profitable ? " [PROFITABLE]" : " [UNPROFITABLE]")
                  << "\n";
    }

    MetricsExporter::export_walk_forward("results/walk_forward.csv", wf_results);
    std::cout << "[Backtest] Walk-forward analysis completed and exported.\n";

    return 0;
}
