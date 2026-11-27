#pragma once

#include "types.hpp"
#include "order_book.hpp"
#include "event.hpp"
#include <optional>

namespace lob {

struct QuoteIntent {
    bool has_bid{false};
    Price bid_price{0};
    Qty bid_qty{0};

    bool has_ask{false};
    Price ask_price{0};
    Qty ask_qty{0};
};

class IStrategy {
public:
    virtual ~IStrategy() = default;

    virtual void on_order_book(const OrderBook& book, Timestamp ts) = 0;
    virtual void on_market_trade(const TradeEvent& trade, Timestamp ts) = 0;
    virtual void on_fill(const Fill& fill, Timestamp ts) = 0;

    [[nodiscard]] virtual std::optional<QuoteIntent> compute_quotes(const OrderBook& book, Timestamp ts) = 0;
    virtual void reset() = 0;
    [[nodiscard]] virtual std::string name() const = 0;
};

} // namespace lob
