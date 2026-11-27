#include "lob/simulator.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numeric>

namespace lob {

Simulator::Simulator(SimulationConfig config)
    : config_(config) {
    results_.config = config;
}

void Simulator::run(IStrategy& strategy, const std::vector<MarketEvent>& events) {
    strategy.reset();
    book_.clear();
    pending_quotes_.clear();
    pending_adverse_.clear();
    bid_quote_ = RestingOrder{};
    ask_quote_ = RestingOrder{};
    inventory_ = 0;
    cash_ = 0.0;
    total_fees_ = 0.0;
    spread_capture_pnl_ = 0.0;
    inventory_pnl_ = 0.0;
    prev_mid_ = 0.0;
    last_snapshot_ts_ = 0;

    results_ = SimulationResults{};
    results_.strategy_name = strategy.name();
    results_.config = config_;

    for (const auto& event : events) {
        std::visit([this, &strategy](auto&& ev) {
            using T = std::decay_t<decltype(ev)>;
            Timestamp current_ts = ev.timestamp;

            // 1. Process pending strategy quotes that have arrived after one-way latency
            process_pending_quotes(current_ts, strategy);

            // 2. Resolve future adverse selection checks (at +1s and +10s)
            resolve_future_adverse_selection(current_ts);

            // 3. Process market event
            if constexpr (std::is_same_v<T, SnapshotEvent>) {
                handle_snapshot(ev);
            } else if constexpr (std::is_same_v<T, DepthDeltaEvent>) {
                handle_depth_delta(ev);
            } else if constexpr (std::is_same_v<T, TradeEvent>) {
                handle_market_trade(ev, strategy);
            }

            // 4. Update strategy and request new quotes
            if (book_.has_bid() && book_.has_ask()) {
                double current_mid = book_.mid() * config_.tick_size;
                if (prev_mid_ > 0.0) {
                    inventory_pnl_ += static_cast<double>(inventory_) * (current_mid - prev_mid_);
                }
                prev_mid_ = current_mid;

                strategy.on_order_book(book_, current_ts);
                auto quote_intent_opt = strategy.compute_quotes(book_, current_ts);
                if (quote_intent_opt.has_value()) {
                    pending_quotes_.push_back(PendingQuote{
                        current_ts + config_.latency_ns,
                        *quote_intent_opt
                    });
                    ++results_.total_quotes_sent;
                }
            }

            // 5. Periodic state snapshot
            record_snapshot_if_due(current_ts);
        }, event);
    }

    // Resolve any remaining adverse selection using final mid
    if (book_.has_bid() && book_.has_ask()) {
        double final_mid = book_.mid() * config_.tick_size;
        for (auto& pa : pending_adverse_) {
            if (!pa.resolved_1s) {
                results_.fills[pa.fill_index].mid_plus_1s = final_mid;
                pa.resolved_1s = true;
            }
            if (!pa.resolved_10s) {
                results_.fills[pa.fill_index].mid_plus_10s = final_mid;
                pa.resolved_10s = true;
            }
        }
    }

    // Final mark-to-market calculations
    double final_mid = (book_.has_bid() && book_.has_ask()) ? (book_.mid() * config_.tick_size) : prev_mid_;
    results_.final_cash = cash_;
    results_.final_inventory = inventory_;
    results_.total_fees = total_fees_;
    results_.total_pnl = cash_ + static_cast<double>(inventory_) * final_mid - total_fees_;
    results_.spread_capture_pnl = spread_capture_pnl_;
    results_.inventory_pnl = inventory_pnl_;
    results_.total_fills_count = results_.fills.size();
    results_.fill_rate = results_.total_quotes_sent > 0
        ? static_cast<double>(results_.total_fills_count) / static_cast<double>(results_.total_quotes_sent)
        : 0.0;

    // Max drawdown and inventory statistics
    double peak_pnl = -1e18;
    double max_dd = 0.0;
    double max_abs_inv = 0.0;
    double sum_abs_inv = 0.0;

    for (const auto& snap : results_.snapshots) {
        if (snap.mtm_pnl > peak_pnl) peak_pnl = snap.mtm_pnl;
        double dd = peak_pnl - snap.mtm_pnl;
        if (dd > max_dd) max_dd = dd;

        double abs_inv = std::abs(static_cast<double>(snap.inventory));
        if (abs_inv > max_abs_inv) max_abs_inv = abs_inv;
        sum_abs_inv += abs_inv;
    }

    results_.max_drawdown = max_dd;
    results_.max_abs_inventory = max_abs_inv;
    results_.mean_abs_inventory = results_.snapshots.empty() ? 0.0 : sum_abs_inv / static_cast<double>(results_.snapshots.size());

    // Compute average signed adverse selection (+ means favorable move, - means picked off)
    double sum_adv_1s = 0.0;
    double sum_adv_10s = 0.0;
    size_t count_adv = 0;

    for (const auto& f : results_.fills) {
        if (f.mid_at_fill > 0.0 && f.mid_plus_1s > 0.0) {
            double adv_1s = (f.side == Side::Buy)
                ? (f.mid_plus_1s - f.mid_at_fill) / f.mid_at_fill * 10000.0
                : (f.mid_at_fill - f.mid_plus_1s) / f.mid_at_fill * 10000.0;

            double adv_10s = (f.side == Side::Buy)
                ? (f.mid_plus_10s - f.mid_at_fill) / f.mid_at_fill * 10000.0
                : (f.mid_at_fill - f.mid_plus_10s) / f.mid_at_fill * 10000.0;

            sum_adv_1s += adv_1s;
            sum_adv_10s += adv_10s;
            ++count_adv;
        }
    }

    if (count_adv > 0) {
        results_.avg_adverse_selection_1s_bps = sum_adv_1s / static_cast<double>(count_adv);
        results_.avg_adverse_selection_10s_bps = sum_adv_10s / static_cast<double>(count_adv);
    }

    // Compute Annualized Sharpe Ratio from snapshots (assuming 1s snapshot intervals, 31,536,000 sec/year)
    if (results_.snapshots.size() > 10) {
        std::vector<double> pnl_diffs;
        pnl_diffs.reserve(results_.snapshots.size() - 1);
        for (size_t i = 1; i < results_.snapshots.size(); ++i) {
            pnl_diffs.push_back(results_.snapshots[i].mtm_pnl - results_.snapshots[i - 1].mtm_pnl);
        }

        double mean_diff = std::accumulate(pnl_diffs.begin(), pnl_diffs.end(), 0.0) / static_cast<double>(pnl_diffs.size());
        double sq_sum = 0.0;
        for (double d : pnl_diffs) {
            sq_sum += (d - mean_diff) * (d - mean_diff);
        }
        double std_diff = std::sqrt(sq_sum / static_cast<double>(pnl_diffs.size() - 1));

        if (std_diff > 1e-9) {
            // Annualize 1-second intervals: sqrt(365 * 24 * 3600) = sqrt(31,536,000) ~ 5615.7
            results_.sharpe_ratio = (mean_diff / std_diff) * std::sqrt(31536000.0);
        }
    }
}

void Simulator::process_pending_quotes(Timestamp current_ts, IStrategy&) {
    while (!pending_quotes_.empty() && pending_quotes_.front().arrival_ts <= current_ts) {
        PendingQuote pq = pending_quotes_.front();
        pending_quotes_.pop_front();

        // 1. Process Bid quote
        if (pq.intent.has_bid) {
            if (!bid_quote_.active || bid_quote_.price != pq.intent.bid_price || bid_quote_.qty != pq.intent.bid_qty) {
                bid_quote_.id = next_own_order_id_++;
                bid_quote_.side = Side::Buy;
                bid_quote_.price = pq.intent.bid_price;
                bid_quote_.qty = pq.intent.bid_qty;
                // Capture queue position: displayed volume resting at our price in the book
                bid_quote_.qty_ahead = book_.volume_at_price(Side::Buy, pq.intent.bid_price);
                bid_quote_.active = true;
                bid_quote_.placed_ts = pq.arrival_ts;
            }
        } else {
            bid_quote_.active = false;
        }

        // 2. Process Ask quote
        if (pq.intent.has_ask) {
            if (!ask_quote_.active || ask_quote_.price != pq.intent.ask_price || ask_quote_.qty != pq.intent.ask_qty) {
                ask_quote_.id = next_own_order_id_++;
                ask_quote_.side = Side::Sell;
                ask_quote_.price = pq.intent.ask_price;
                ask_quote_.qty = pq.intent.ask_qty;
                ask_quote_.qty_ahead = book_.volume_at_price(Side::Sell, pq.intent.ask_price);
                ask_quote_.active = true;
                ask_quote_.placed_ts = pq.arrival_ts;
            }
        } else {
            ask_quote_.active = false;
        }
    }
}

void Simulator::handle_market_trade(const TradeEvent& trade, IStrategy& strategy) {
    strategy.on_market_trade(trade, trade.timestamp);

    // Case 1: Taker Buy trade lifts the Asks
    if (trade.taker_side == Side::Buy) {
        if (ask_quote_.active && ask_quote_.price <= trade.price) {
            if (trade.price > ask_quote_.price) {
                // Whole price level was completely swept
                ask_quote_.qty_ahead = 0;
                Qty fill_qty = std::min(ask_quote_.qty, trade.qty);
                execute_fill(ask_quote_, ask_quote_.price, fill_qty, trade.timestamp, strategy);
            } else if (trade.price == ask_quote_.price) {
                // Trade executed at our exact price level
                Qty trade_qty = trade.qty;
                if (ask_quote_.qty_ahead > 0) {
                    Qty ahead_filled = std::min(ask_quote_.qty_ahead, trade_qty);
                    ask_quote_.qty_ahead -= ahead_filled;
                    trade_qty -= ahead_filled;
                }
                if (trade_qty > 0 && ask_quote_.active) {
                    Qty fill_qty = std::min(ask_quote_.qty, trade_qty);
                    execute_fill(ask_quote_, ask_quote_.price, fill_qty, trade.timestamp, strategy);
                }
            }
        }
    }
    // Case 2: Taker Sell trade hits the Bids
    else {
        if (bid_quote_.active && bid_quote_.price >= trade.price) {
            if (trade.price < bid_quote_.price) {
                // Whole price level was completely swept
                bid_quote_.qty_ahead = 0;
                Qty fill_qty = std::min(bid_quote_.qty, trade.qty);
                execute_fill(bid_quote_, bid_quote_.price, fill_qty, trade.timestamp, strategy);
            } else if (trade.price == bid_quote_.price) {
                // Trade executed at our exact price level
                Qty trade_qty = trade.qty;
                if (bid_quote_.qty_ahead > 0) {
                    Qty ahead_filled = std::min(bid_quote_.qty_ahead, trade_qty);
                    bid_quote_.qty_ahead -= ahead_filled;
                    trade_qty -= ahead_filled;
                }
                if (trade_qty > 0 && bid_quote_.active) {
                    Qty fill_qty = std::min(bid_quote_.qty, trade_qty);
                    execute_fill(bid_quote_, bid_quote_.price, fill_qty, trade.timestamp, strategy);
                }
            }
        }
    }
}

void Simulator::handle_depth_delta(const DepthDeltaEvent& delta) {
    Qty old_vol = book_.volume_at_price(delta.side, delta.price);

    // Apply update to the order book
    if (delta.qty == 0) {
        book_.clear_level(delta.side, delta.price);
    } else {
        // Set new volume at price
        Qty diff = delta.qty - old_vol;
        if (diff > 0) {
            book_.add_limit(10'000'000 + static_cast<OrderId>(delta.price), delta.side, delta.price, diff, delta.timestamp);
        } else if (diff < 0) {
            // Cancellations occurred at this price level
            if (delta.side == Side::Buy && bid_quote_.active && bid_quote_.price == delta.price) {
                if (config_.cancel_attribution == CancelAttribution::Proportional && old_vol > 0) {
                    double ratio = static_cast<double>(delta.qty) / static_cast<double>(old_vol);
                    bid_quote_.qty_ahead = static_cast<Qty>(std::round(static_cast<double>(bid_quote_.qty_ahead) * ratio));
                }
                // Under Pessimistic: qty_ahead is not reduced (cancels assumed behind us)
            } else if (delta.side == Side::Sell && ask_quote_.active && ask_quote_.price == delta.price) {
                if (config_.cancel_attribution == CancelAttribution::Proportional && old_vol > 0) {
                    double ratio = static_cast<double>(delta.qty) / static_cast<double>(old_vol);
                    ask_quote_.qty_ahead = static_cast<Qty>(std::round(static_cast<double>(ask_quote_.qty_ahead) * ratio));
                }
            }
        }
    }
}

void Simulator::handle_snapshot(const SnapshotEvent& snap) {
    book_.clear();
    OrderId dummy_id = 1;
    for (const auto& b : snap.bids) {
        book_.add_limit(dummy_id++, Side::Buy, b.price, b.total_qty, snap.timestamp);
    }
    for (const auto& a : snap.asks) {
        book_.add_limit(dummy_id++, Side::Sell, a.price, a.total_qty, snap.timestamp);
    }
}

void Simulator::execute_fill(RestingOrder& order, Price fill_price, Qty fill_qty, Timestamp ts, IStrategy& strategy) {
    double real_price = static_cast<double>(fill_price) * config_.tick_size;
    double notional = real_price * static_cast<double>(fill_qty);
    double fee = notional * (config_.maker_fee_bps / 10000.0);
    double mid_at_fill = (book_.has_bid() && book_.has_ask()) ? (book_.mid() * config_.tick_size) : real_price;

    if (order.side == Side::Buy) {
        inventory_ += fill_qty;
        cash_ -= notional;
        spread_capture_pnl_ += (mid_at_fill - real_price) * static_cast<double>(fill_qty);
    } else {
        inventory_ -= fill_qty;
        cash_ += notional;
        spread_capture_pnl_ += (real_price - mid_at_fill) * static_cast<double>(fill_qty);
    }
    total_fees_ += fee;

    order.qty -= fill_qty;
    if (order.qty <= 0) {
        order.active = false;
    }

    size_t fill_idx = results_.fills.size();
    results_.fills.push_back(SimulatedFill{
        ts,
        order.side,
        fill_price,
        fill_qty,
        fee,
        mid_at_fill,
        0.0, // to be resolved at +1s
        0.0  // to be resolved at +10s
    });

    // Schedule adverse selection checks
    pending_adverse_.push_back(PendingAdverseCheck{
        fill_idx,
        ts + 1'000'000'000LL,  // +1s
        ts + 10'000'000'000LL, // +10s
        false,
        false
    });

    Fill fill_event{
        order.id,
        0, // market taker
        fill_price,
        fill_qty,
        ts,
        order.side
    };
    strategy.on_fill(fill_event, ts);
}

void Simulator::resolve_future_adverse_selection(Timestamp current_ts) {
    if (!book_.has_bid() || !book_.has_ask()) return;
    double current_mid = book_.mid() * config_.tick_size;

    while (!pending_adverse_.empty()) {
        auto& pa = pending_adverse_.front();
        if (!pa.resolved_1s && current_ts >= pa.target_1s_ts) {
            results_.fills[pa.fill_index].mid_plus_1s = current_mid;
            pa.resolved_1s = true;
        }
        if (!pa.resolved_10s && current_ts >= pa.target_10s_ts) {
            results_.fills[pa.fill_index].mid_plus_10s = current_mid;
            pa.resolved_10s = true;
        }
        if (pa.resolved_1s && pa.resolved_10s) {
            pending_adverse_.pop_front();
        } else {
            break;
        }
    }
}

void Simulator::record_snapshot_if_due(Timestamp ts) {
    if (ts - last_snapshot_ts_ < config_.record_interval_ns) {
        return;
    }
    last_snapshot_ts_ = ts;

    double current_mid = (book_.has_bid() && book_.has_ask()) ? (book_.mid() * config_.tick_size) : prev_mid_;
    double mtm = cash_ + static_cast<double>(inventory_) * current_mid - total_fees_;

    results_.snapshots.push_back(SimSnapshot{
        ts,
        current_mid,
        inventory_,
        cash_,
        mtm,
        total_fees_,
        spread_capture_pnl_,
        inventory_pnl_
    });
}

} // namespace lob
