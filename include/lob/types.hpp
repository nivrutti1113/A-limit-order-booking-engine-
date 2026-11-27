#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <limits>

namespace lob {

using Price = int64_t;       // Integer ticks (e.g., 0.01 USDT = 1 tick)
using Qty = int64_t;         // Integer lots (e.g., 0.001 BTC = 1 lot)
using OrderId = uint64_t;     // Unique 64-bit unsigned identifier
using Timestamp = int64_t;   // Nanoseconds since UNIX epoch

constexpr Price INVALID_PRICE = std::numeric_limits<Price>::min();
constexpr Price MAX_PRICE = std::numeric_limits<Price>::max();
constexpr Qty INVALID_QTY = -1;

enum class Side : uint8_t {
    Buy = 0,
    Sell = 1
};

inline constexpr std::string_view to_string(Side side) noexcept {
    return side == Side::Buy ? "BUY" : "SELL";
}

inline constexpr Side opposite_side(Side side) noexcept {
    return side == Side::Buy ? Side::Sell : Side::Buy;
}

struct Fill {
    OrderId maker_order_id{0};
    OrderId taker_order_id{0};
    Price price{0};
    Qty qty{0};
    Timestamp timestamp{0};
    Side taker_side{Side::Buy};

    bool operator==(const Fill& other) const noexcept {
        return maker_order_id == other.maker_order_id &&
               taker_order_id == other.taker_order_id &&
               price == other.price &&
               qty == other.qty &&
               timestamp == other.timestamp &&
               taker_side == other.taker_side;
    }
};

struct LevelDepth {
    Price price{0};
    Qty total_qty{0};
    uint32_t order_count{0};
};

struct OrderInfo {
    OrderId id{0};
    Price price{0};
    Qty qty{0};
    Timestamp timestamp{0};
    Side side{Side::Buy};
};

} // namespace lob
