#pragma once

#include "strategy.hpp"
#include <cmath>
#include <cstdint>
#include <string>
#include <iostream>

namespace lob {

struct ASParams {
    double gamma{0.1};              // Risk aversion parameter gamma > 0
    double k{1.5};                  // Order arrival intensity exponent
    double A{140.0};                // Order arrival intensity base multiplier
    double time_horizon_s{180.0};   // Rolling horizon T - t in seconds
    double vol_alpha{0.05};         // EWMA smoothing parameter for return volatility
    Qty max_inventory{10};          // Hard risk limit: |q| <= max_inventory
    Qty quote_size{1};              // Order size in lots
    double max_drawdown_limit{500.0}; // Kill-switch threshold ($)
    double tick_size{0.01};         // Real price per tick ($)
};

class AvellanedaStoikovStrategy : public IStrategy {
public:
    explicit AvellanedaStoikovStrategy(ASParams params = {})
        : params_(params) {
        reset();
    }

    void on_order_book(const OrderBook& book, Timestamp ts) override;
    void on_market_trade(const TradeEvent& trade, Timestamp ts) override;
    void on_fill(const Fill& fill, Timestamp ts) override;

    [[nodiscard]] std::optional<QuoteIntent> compute_quotes(const OrderBook& book, Timestamp ts) override;
    void reset() override;
    [[nodiscard]] std::string name() const override { return "AvellanedaStoikov"; }

    // Risk diagnostics
    [[nodiscard]] Qty inventory() const noexcept { return inventory_; }
    [[nodiscard]] double realized_vol() const noexcept { return std::sqrt(variance_); }
    [[nodiscard]] size_t inventory_limit_binds() const noexcept { return inventory_limit_binds_; }
    [[nodiscard]] size_t drawdown_limit_binds() const noexcept { return drawdown_limit_binds_; }
    [[nodiscard]] bool is_kill_switch_active() const noexcept { return kill_switch_active_; }

private:
    ASParams params_;
    Qty inventory_{0};
    double cash_{0.0};
    double peak_pnl_{-1e18};
    double prev_mid_{0.0};
    double variance_{0.0001}; // Prior initial variance
    Timestamp last_quote_ts_{0};
    bool kill_switch_active_{false};

    size_t inventory_limit_binds_{0};
    size_t drawdown_limit_binds_{0};
};

// ============================================================================
// Baseline 1: Symmetric Fixed Spread Quoting around Mid (No Inventory Skew)
// ============================================================================
struct FixedSpreadParams {
    Price half_spread_ticks{2};     // Half-spread in ticks
    Qty max_inventory{10};
    Qty quote_size{1};
    double max_drawdown_limit{500.0};
    double tick_size{0.01};
};

class SymmetricFixedSpreadStrategy : public IStrategy {
public:
    explicit SymmetricFixedSpreadStrategy(FixedSpreadParams params = {})
        : params_(params) {
        reset();
    }

    void on_order_book(const OrderBook& book, Timestamp ts) override;
    void on_market_trade(const TradeEvent& trade, Timestamp ts) override;
    void on_fill(const Fill& fill, Timestamp ts) override;

    [[nodiscard]] std::optional<QuoteIntent> compute_quotes(const OrderBook& book, Timestamp ts) override;
    void reset() override;
    [[nodiscard]] std::string name() const override { return "Baseline_SymmetricFixedSpread"; }

    [[nodiscard]] Qty inventory() const noexcept { return inventory_; }
    [[nodiscard]] size_t inventory_limit_binds() const noexcept { return inventory_limit_binds_; }
    [[nodiscard]] size_t drawdown_limit_binds() const noexcept { return drawdown_limit_binds_; }

private:
    FixedSpreadParams params_;
    Qty inventory_{0};
    double cash_{0.0};
    double peak_pnl_{-1e18};
    bool kill_switch_active_{false};
    size_t inventory_limit_binds_{0};
    size_t drawdown_limit_binds_{0};
};

// ============================================================================
// Baseline 2: Fixed Spread with Linear Inventory Skew: r = s - c * q
// ============================================================================
struct LinearSkewParams {
    Price half_spread_ticks{2};
    double skew_coefficient_ticks{0.5}; // c ticks per unit of inventory
    Qty max_inventory{10};
    Qty quote_size{1};
    double max_drawdown_limit{500.0};
    double tick_size{0.01};
};

class LinearInventorySkewStrategy : public IStrategy {
public:
    explicit LinearInventorySkewStrategy(LinearSkewParams params = {})
        : params_(params) {
        reset();
    }

    void on_order_book(const OrderBook& book, Timestamp ts) override;
    void on_market_trade(const TradeEvent& trade, Timestamp ts) override;
    void on_fill(const Fill& fill, Timestamp ts) override;

    [[nodiscard]] std::optional<QuoteIntent> compute_quotes(const OrderBook& book, Timestamp ts) override;
    void reset() override;
    [[nodiscard]] std::string name() const override { return "Baseline_LinearInventorySkew"; }

    [[nodiscard]] Qty inventory() const noexcept { return inventory_; }
    [[nodiscard]] size_t inventory_limit_binds() const noexcept { return inventory_limit_binds_; }
    [[nodiscard]] size_t drawdown_limit_binds() const noexcept { return drawdown_limit_binds_; }

private:
    LinearSkewParams params_;
    Qty inventory_{0};
    double cash_{0.0};
    double peak_pnl_{-1e18};
    bool kill_switch_active_{false};
    size_t inventory_limit_binds_{0};
    size_t drawdown_limit_binds_{0};
};

// ============================================================================
// Baseline 3: Do Nothing Benchmark (Zero Trades, Zero PnL)
// ============================================================================
class DoNothingStrategy : public IStrategy {
public:
    void on_order_book(const OrderBook&, Timestamp) override {}
    void on_market_trade(const TradeEvent&, Timestamp) override {}
    void on_fill(const Fill&, Timestamp) override {}
    [[nodiscard]] std::optional<QuoteIntent> compute_quotes(const OrderBook&, Timestamp) override {
        return std::nullopt;
    }
    void reset() override {}
    [[nodiscard]] std::string name() const override { return "Baseline_DoNothing"; }
};

} // namespace lob
