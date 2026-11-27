#pragma once

#include "types.hpp"
#include <cstdint>
#include <string>
#include <variant>

namespace lob {

enum class MarketEventType : uint8_t {
    DepthDelta,
    Trade,
    Snapshot
};

struct DepthDeltaEvent {
    Timestamp timestamp{0};
    Side side{Side::Buy};
    Price price{0};
    Qty qty{0}; // 0 = price level deleted/empty
};

struct TradeEvent {
    Timestamp timestamp{0};
    Price price{0};
    Qty qty{0};
    Side taker_side{Side::Buy};
};

struct SnapshotEvent {
    Timestamp timestamp{0};
    std::vector<LevelDepth> bids;
    std::vector<LevelDepth> asks;
};

using MarketEvent = std::variant<DepthDeltaEvent, TradeEvent, SnapshotEvent>;

} // namespace lob
