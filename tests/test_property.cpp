#include "lob/order_book.hpp"
#include <iostream>
#include <random>
#include <vector>
#include <chrono>

using namespace lob;

int main() {
    std::cout << "[Property Test] Initializing 1,000,000 random operations invariant test..." << std::endl;

    OrderBook book(2'000'000, 2'097'152);
    std::mt19937_64 rng(1337); // Fixed random seed

    std::uniform_int_distribution<int> op_dist(0, 9);
    std::normal_distribution<double> price_offset(0.0, 15.0);
    std::uniform_int_distribution<int64_t> qty_dist(1, 100);

    Price mid = 50000;
    OrderId next_id = 1;
    std::vector<OrderId> active_ids;
    active_ids.reserve(500'000);

    const int TOTAL_OPS = 1'000'000;
    auto start_time = std::chrono::steady_clock::now();

    for (int step = 1; step <= TOTAL_OPS; ++step) {
        int op = op_dist(rng);
        Timestamp ts = step * 1000;

        if (op < 6 || active_ids.empty()) {
            // 60% Add Limit
            OrderId id = next_id++;
            Side side = (rng() % 2 == 0) ? Side::Buy : Side::Sell;
            int64_t offset = static_cast<int64_t>(std::abs(price_offset(rng))) + 1;
            Price price = (side == Side::Buy) ? (mid - offset) : (mid + offset);
            Qty qty = qty_dist(rng);

            book.add_limit(id, side, price, qty, ts);
            if (book.find_order(id).has_value()) {
                active_ids.push_back(id);
            }
        } else if (op < 8) {
            // 20% Cancel
            size_t idx = rng() % active_ids.size();
            OrderId id = active_ids[idx];
            active_ids[idx] = active_ids.back();
            active_ids.pop_back();
            book.cancel(id);
        } else if (op == 8) {
            // 10% Modify
            size_t idx = rng() % active_ids.size();
            OrderId id = active_ids[idx];
            Qty new_qty = qty_dist(rng);
            book.modify(id, new_qty, ts);
        } else {
            // 10% Market Order
            OrderId id = next_id++;
            Side side = (rng() % 2 == 0) ? Side::Buy : Side::Sell;
            Qty qty = qty_dist(rng) / 2 + 1;
            book.add_market(id, side, qty, ts);
        }

        // Dynamically adjust mid if orders drift
        if (book.has_bid() && book.has_ask()) {
            mid = book.mid_ticks();
        }

        // Check invariants on every single operation
        book.assert_invariants();

        if (step % 250'000 == 0) {
            std::cout << "  Passed " << step << " operations / " << TOTAL_OPS
                      << " (active orders: " << book.resting_order_count() << ")" << std::endl;
        }
    }

    auto end_time = std::chrono::steady_clock::now();
    double elapsed_sec = std::chrono::duration<double>(end_time - start_time).count();

    std::cout << "[Property Test] PASSED: 1,000,000 operations verified with 0 invariant violations in "
              << elapsed_sec << " seconds (" << (TOTAL_OPS / elapsed_sec / 1e6) << " MOPS)." << std::endl;

    return 0;
}
