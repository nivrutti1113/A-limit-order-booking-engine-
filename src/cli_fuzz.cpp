#include "lob/order_book.hpp"
#include <iostream>
#include <string>
#include <vector>

using namespace lob;

int main() {
    std::ios_base::sync_with_stdio(false);
    std::cin.tie(nullptr);

    OrderBook book;
    std::string op;

    while (std::cin >> op) {
        if (op == "L") { // Limit: L <id> <side> <price> <qty> <ts>
            OrderId id;
            std::string side_str;
            Price price;
            Qty qty;
            Timestamp ts;
            if (!(std::cin >> id >> side_str >> price >> qty >> ts)) break;
            Side side = (side_str == "BUY" || side_str == "B") ? Side::Buy : Side::Sell;
            const auto& fills = book.add_limit(id, side, price, qty, ts);
            std::cout << "FILLS " << fills.size();
            for (const auto& f : fills) {
                std::cout << " " << f.maker_order_id << ":" << f.taker_order_id
                          << ":" << f.price << ":" << f.qty;
            }
            std::cout << "\n";
        } else if (op == "M") { // Market: M <id> <side> <qty> <ts>
            OrderId id;
            std::string side_str;
            Qty qty;
            Timestamp ts;
            if (!(std::cin >> id >> side_str >> qty >> ts)) break;
            Side side = (side_str == "BUY" || side_str == "B") ? Side::Buy : Side::Sell;
            const auto& fills = book.add_market(id, side, qty, ts);
            std::cout << "FILLS " << fills.size();
            for (const auto& f : fills) {
                std::cout << " " << f.maker_order_id << ":" << f.taker_order_id
                          << ":" << f.price << ":" << f.qty;
            }
            std::cout << "\n";
        } else if (op == "C") { // Cancel: C <id>
            OrderId id;
            if (!(std::cin >> id)) break;
            bool ok = book.cancel(id);
            std::cout << "CANCEL " << (ok ? 1 : 0) << "\n";
        } else if (op == "U") { // Update/Modify: U <id> <new_qty> <ts>
            OrderId id;
            Qty new_qty;
            Timestamp ts;
            if (!(std::cin >> id >> new_qty >> ts)) break;
            bool ok = book.modify(id, new_qty, ts);
            std::cout << "MODIFY " << (ok ? 1 : 0) << "\n";
        } else if (op == "D") { // Depth: D <side> <n>
            std::string side_str;
            size_t n;
            if (!(std::cin >> side_str >> n)) break;
            Side side = (side_str == "BUY" || side_str == "B") ? Side::Buy : Side::Sell;
            auto depths = book.depth(side, n);
            std::cout << "DEPTH " << depths.size();
            for (const auto& d : depths) {
                std::cout << " " << d.price << ":" << d.total_qty;
            }
            std::cout << "\n";
        }
        std::cout.flush();
    }
    return 0;
}
