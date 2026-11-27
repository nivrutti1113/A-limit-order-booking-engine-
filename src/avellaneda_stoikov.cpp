#include "lob/avellaneda_stoikov.hpp"
#include <algorithm>
#include <cmath>

namespace lob {

// ============================================================================
// Avellaneda-Stoikov Strategy
// ============================================================================

void AvellanedaStoikovStrategy::reset() {
    inventory_ = 0;
    cash_ = 0.0;
    peak_pnl_ = -1e18;
    prev_mid_ = 0.0;
    variance_ = 0.04; // Baseline default variance (0.2 ticks std dev)
    last_quote_ts_ = 0;
    kill_switch_active_ = false;
    inventory_limit_binds_ = 0;
    drawdown_limit_binds_ = 0;
}

void AvellanedaStoikovStrategy::on_order_book(const OrderBook& book, Timestamp) {
    if (!book.has_bid() || !book.has_ask()) return;

    double mid = book.mid();
    if (prev_mid_ > 0.0) {
        double ret_ticks = mid - prev_mid_;
        variance_ = (1.0 - params_.vol_alpha) * variance_ + params_.vol_alpha * (ret_ticks * ret_ticks);
        // Floor variance to avoid numerical collapse
        variance_ = std::max(variance_, 1e-6);
    }
    prev_mid_ = mid;

    // Check drawdown kill switch
    double current_pnl = cash_ + static_cast<double>(inventory_) * mid * params_.tick_size;
    if (current_pnl > peak_pnl_) {
        peak_pnl_ = current_pnl;
    }
    double drawdown = peak_pnl_ - current_pnl;
    if (drawdown > params_.max_drawdown_limit) {
        kill_switch_active_ = true;
        ++drawdown_limit_binds_;
    }
}

void AvellanedaStoikovStrategy::on_market_trade(const TradeEvent&, Timestamp) {}

void AvellanedaStoikovStrategy::on_fill(const Fill& fill, Timestamp) {
    double fill_notional = static_cast<double>(fill.price) * params_.tick_size * static_cast<double>(fill.qty);
    if (fill.taker_side == Side::Sell) {
        // Taker sold to our resting bid -> we bought
        inventory_ += fill.qty;
        cash_ -= fill_notional;
    } else {
        // Taker bought from our resting ask -> we sold
        inventory_ -= fill.qty;
        cash_ += fill_notional;
    }
}

std::optional<QuoteIntent> AvellanedaStoikovStrategy::compute_quotes(const OrderBook& book, Timestamp) {
    if (kill_switch_active_) return std::nullopt;
    if (!book.has_bid() || !book.has_ask()) return std::nullopt;

    double s = book.mid();
    double q = static_cast<double>(inventory_);
    double gamma = params_.gamma;
    double k = params_.k;
    double T_minus_t = params_.time_horizon_s;
    double sigma2 = variance_;

    // Avellaneda-Stoikov formula:
    // r(s, q, t) = s - q * gamma * sigma^2 * (T - t)
    // delta(s, q, t) = gamma * sigma^2 * (T - t) + (2 / gamma) * ln(1 + gamma / k)
    double r = s - q * gamma * sigma2 * T_minus_t;
    double spread_component = gamma * sigma2 * T_minus_t + (2.0 / gamma) * std::log(1.0 + gamma / k);
    double half_spread = std::max(1.0, spread_component / 2.0); // At least 1 tick half-spread

    Price raw_bid = static_cast<Price>(std::floor(r - half_spread));
    Price raw_ask = static_cast<Price>(std::ceil(r + half_spread));

    // Clamp quotes so as not to cross the book
    Price max_bid = book.best_ask() - 1;
    Price min_ask = book.best_bid() + 1;
    Price bid_price = std::min(raw_bid, max_bid);
    Price ask_price = std::max(raw_ask, min_ask);

    if (bid_price >= ask_price) {
        bid_price = book.best_bid();
        ask_price = book.best_ask();
    }

    QuoteIntent intent;
    bool quote_bid = true;
    bool quote_ask = true;

    // Hard risk limits: max inventory
    if (inventory_ >= params_.max_inventory) {
        quote_bid = false;
        ++inventory_limit_binds_;
    }
    if (inventory_ <= -params_.max_inventory) {
        quote_ask = false;
        ++inventory_limit_binds_;
    }

    if (quote_bid) {
        intent.has_bid = true;
        intent.bid_price = bid_price;
        intent.bid_qty = params_.quote_size;
    }
    if (quote_ask) {
        intent.has_ask = true;
        intent.ask_price = ask_price;
        intent.ask_qty = params_.quote_size;
    }

    if (!intent.has_bid && !intent.has_ask) {
        return std::nullopt;
    }
    return intent;
}

// ============================================================================
// Baseline 1: Symmetric Fixed Spread Quoting
// ============================================================================

void SymmetricFixedSpreadStrategy::reset() {
    inventory_ = 0;
    cash_ = 0.0;
    peak_pnl_ = -1e18;
    kill_switch_active_ = false;
    inventory_limit_binds_ = 0;
    drawdown_limit_binds_ = 0;
}

void SymmetricFixedSpreadStrategy::on_order_book(const OrderBook& book, Timestamp) {
    if (!book.has_bid() || !book.has_ask()) return;

    double mid = book.mid();
    double current_pnl = cash_ + static_cast<double>(inventory_) * mid * params_.tick_size;
    if (current_pnl > peak_pnl_) {
        peak_pnl_ = current_pnl;
    }
    double drawdown = peak_pnl_ - current_pnl;
    if (drawdown > params_.max_drawdown_limit) {
        kill_switch_active_ = true;
        ++drawdown_limit_binds_;
    }
}

void SymmetricFixedSpreadStrategy::on_market_trade(const TradeEvent&, Timestamp) {}

void SymmetricFixedSpreadStrategy::on_fill(const Fill& fill, Timestamp) {
    double fill_notional = static_cast<double>(fill.price) * params_.tick_size * static_cast<double>(fill.qty);
    if (fill.taker_side == Side::Sell) {
        inventory_ += fill.qty;
        cash_ -= fill_notional;
    } else {
        inventory_ -= fill.qty;
        cash_ += fill_notional;
    }
}

std::optional<QuoteIntent> SymmetricFixedSpreadStrategy::compute_quotes(const OrderBook& book, Timestamp) {
    if (kill_switch_active_) return std::nullopt;
    if (!book.has_bid() || !book.has_ask()) return std::nullopt;

    Price mid = static_cast<Price>(std::round(book.mid()));
    Price bid_price = std::min(mid - params_.half_spread_ticks, book.best_ask() - 1);
    Price ask_price = std::max(mid + params_.half_spread_ticks, book.best_bid() + 1);

    if (bid_price >= ask_price) {
        bid_price = book.best_bid();
        ask_price = book.best_ask();
    }

    QuoteIntent intent;
    bool quote_bid = true;
    bool quote_ask = true;

    if (inventory_ >= params_.max_inventory) {
        quote_bid = false;
        ++inventory_limit_binds_;
    }
    if (inventory_ <= -params_.max_inventory) {
        quote_ask = false;
        ++inventory_limit_binds_;
    }

    if (quote_bid) {
        intent.has_bid = true;
        intent.bid_price = bid_price;
        intent.bid_qty = params_.quote_size;
    }
    if (quote_ask) {
        intent.has_ask = true;
        intent.ask_price = ask_price;
        intent.ask_qty = params_.quote_size;
    }

    if (!intent.has_bid && !intent.has_ask) return std::nullopt;
    return intent;
}

// ============================================================================
// Baseline 2: Fixed Spread with Linear Inventory Skew: r = s - c * q
// ============================================================================

void LinearInventorySkewStrategy::reset() {
    inventory_ = 0;
    cash_ = 0.0;
    peak_pnl_ = -1e18;
    kill_switch_active_ = false;
    inventory_limit_binds_ = 0;
    drawdown_limit_binds_ = 0;
}

void LinearInventorySkewStrategy::on_order_book(const OrderBook& book, Timestamp) {
    if (!book.has_bid() || !book.has_ask()) return;

    double mid = book.mid();
    double current_pnl = cash_ + static_cast<double>(inventory_) * mid * params_.tick_size;
    if (current_pnl > peak_pnl_) {
        peak_pnl_ = current_pnl;
    }
    double drawdown = peak_pnl_ - current_pnl;
    if (drawdown > params_.max_drawdown_limit) {
        kill_switch_active_ = true;
        ++drawdown_limit_binds_;
    }
}

void LinearInventorySkewStrategy::on_market_trade(const TradeEvent&, Timestamp) {}

void LinearInventorySkewStrategy::on_fill(const Fill& fill, Timestamp) {
    double fill_notional = static_cast<double>(fill.price) * params_.tick_size * static_cast<double>(fill.qty);
    if (fill.taker_side == Side::Sell) {
        inventory_ += fill.qty;
        cash_ -= fill_notional;
    } else {
        inventory_ -= fill.qty;
        cash_ += fill_notional;
    }
}

std::optional<QuoteIntent> LinearInventorySkewStrategy::compute_quotes(const OrderBook& book, Timestamp) {
    if (kill_switch_active_) return std::nullopt;
    if (!book.has_bid() || !book.has_ask()) return std::nullopt;

    double mid = book.mid();
    double r = mid - params_.skew_coefficient_ticks * static_cast<double>(inventory_);

    Price raw_bid = static_cast<Price>(std::floor(r - params_.half_spread_ticks));
    Price raw_ask = static_cast<Price>(std::ceil(r + params_.half_spread_ticks));

    Price bid_price = std::min(raw_bid, book.best_ask() - 1);
    Price ask_price = std::max(raw_ask, book.best_bid() + 1);

    if (bid_price >= ask_price) {
        bid_price = book.best_bid();
        ask_price = book.best_ask();
    }

    QuoteIntent intent;
    bool quote_bid = true;
    bool quote_ask = true;

    if (inventory_ >= params_.max_inventory) {
        quote_bid = false;
        ++inventory_limit_binds_;
    }
    if (inventory_ <= -params_.max_inventory) {
        quote_ask = false;
        ++inventory_limit_binds_;
    }

    if (quote_bid) {
        intent.has_bid = true;
        intent.bid_price = bid_price;
        intent.bid_qty = params_.quote_size;
    }
    if (quote_ask) {
        intent.has_ask = true;
        intent.ask_price = ask_price;
        intent.ask_qty = params_.quote_size;
    }

    if (!intent.has_bid && !intent.has_ask) return std::nullopt;
    return intent;
}

} // namespace lob
