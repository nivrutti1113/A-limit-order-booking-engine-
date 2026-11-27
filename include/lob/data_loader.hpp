#pragma once

#include "event.hpp"
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <iostream>

namespace lob {

class DataLoader {
public:
    static std::vector<MarketEvent> load_csv(const std::string& path, size_t max_events = 0) {
        std::vector<MarketEvent> events;
        std::ifstream file(path);
        if (!file.is_open()) {
            std::cerr << "DataLoader Error: Could not open file " << path << std::endl;
            return events;
        }

        std::string line;
        // Skip header if present
        if (std::getline(file, line)) {
            if (line.rfind("event_type", 0) != 0) {
                // Not header, rewind or parse
                file.seekg(0);
            }
        }

        SnapshotEvent current_snapshot;
        bool in_snapshot = false;

        events.reserve(max_events > 0 ? max_events : 100'000);

        while (std::getline(file, line)) {
            if (line.empty()) continue;

            // Format: type,timestamp,side,price,qty
            std::stringstream ss(line);
            std::string type_str, ts_str, side_str, px_str, qty_str;

            if (!std::getline(ss, type_str, ',')) continue;
            if (!std::getline(ss, ts_str, ',')) continue;
            if (!std::getline(ss, side_str, ',')) continue;
            if (!std::getline(ss, px_str, ',')) continue;
            if (!std::getline(ss, qty_str, ',')) continue;

            char type = type_str.empty() ? ' ' : type_str[0];
            Timestamp ts = std::stoll(ts_str);
            Side side = (side_str == "BUY" || side_str == "B") ? Side::Buy : Side::Sell;
            Price px = std::stoll(px_str);
            Qty qty = std::stoll(qty_str);

            if (type == 'S') {
                if (!in_snapshot) {
                    in_snapshot = true;
                    current_snapshot = SnapshotEvent{};
                    current_snapshot.timestamp = ts;
                }
                if (side == Side::Buy) {
                    current_snapshot.bids.push_back(LevelDepth{px, qty, 1});
                } else {
                    current_snapshot.asks.push_back(LevelDepth{px, qty, 1});
                }
            } else {
                if (in_snapshot) {
                    events.push_back(current_snapshot);
                    in_snapshot = false;
                }
                if (type == 'D') {
                    events.push_back(DepthDeltaEvent{ts, side, px, qty});
                } else if (type == 'T') {
                    events.push_back(TradeEvent{ts, px, qty, side});
                }
            }

            if (max_events > 0 && events.size() >= max_events) {
                break;
            }
        }

        if (in_snapshot) {
            events.push_back(current_snapshot);
        }

        std::cout << "[DataLoader] Loaded " << events.size() << " market events from " << path << std::endl;
        return events;
    }
};

} // namespace lob
