#include <gtest/gtest.h>
#include "lob/order_book.hpp"
#include <random>

using namespace lob;

// Test both implementations with a typed test suite
template <typename T>
class OrderBookTypedTest : public ::testing::Test {
protected:
    T book;
};

using Implementations = ::testing::Types<OrderBookMap, OrderBookFlat>;
TYPED_TEST_SUITE(OrderBookTypedTest, Implementations);

TYPED_TEST(OrderBookTypedTest, EmptyBookQueries) {
    auto& book = this->book;
    EXPECT_EQ(book.best_bid(), INVALID_PRICE);
    EXPECT_EQ(book.best_ask(), INVALID_PRICE);
    EXPECT_EQ(book.spread(), INVALID_PRICE);
    EXPECT_EQ(book.mid(), 0.0);
    EXPECT_EQ(book.mid_ticks(), INVALID_PRICE);
    EXPECT_FALSE(book.has_bid());
    EXPECT_FALSE(book.has_ask());
    EXPECT_EQ(book.resting_order_count(), 0u);
}

TYPED_TEST(OrderBookTypedTest, AddLimitBasicResting) {
    auto& book = this->book;
    auto fills = book.add_limit(1, Side::Buy, 100, 10, 1000);
    EXPECT_TRUE(fills.empty());
    EXPECT_EQ(book.best_bid(), 100);
    EXPECT_EQ(book.volume_at_price(Side::Buy, 100), 10);
    EXPECT_EQ(book.resting_order_count(), 1u);

    auto fills_ask = book.add_limit(2, Side::Sell, 105, 15, 1001);
    EXPECT_TRUE(fills_ask.empty());
    EXPECT_EQ(book.best_ask(), 105);
    EXPECT_EQ(book.volume_at_price(Side::Sell, 105), 15);
    EXPECT_EQ(book.spread(), 5);
    EXPECT_DOUBLE_EQ(book.mid(), 102.5);
    EXPECT_EQ(book.mid_ticks(), 102);
    EXPECT_EQ(book.resting_order_count(), 2u);
}

TYPED_TEST(OrderBookTypedTest, PriceTimePriorityFIFO) {
    auto& book = this->book;
    // Two orders at same bid price
    book.add_limit(1, Side::Buy, 100, 10, 1000);
    book.add_limit(2, Side::Buy, 100, 20, 1001);
    EXPECT_EQ(book.volume_at_price(Side::Buy, 100), 30);

    // Incoming marketable sell order for 15 lots
    auto fills = book.add_limit(3, Side::Sell, 100, 15, 1002);
    ASSERT_EQ(fills.size(), 2u);

    // First fill: maker=1, qty=10 (order 1 filled completely)
    EXPECT_EQ(fills[0].maker_order_id, 1u);
    EXPECT_EQ(fills[0].taker_order_id, 3u);
    EXPECT_EQ(fills[0].price, 100);
    EXPECT_EQ(fills[0].qty, 10);

    // Second fill: maker=2, qty=5 (order 2 partially filled)
    EXPECT_EQ(fills[1].maker_order_id, 2u);
    EXPECT_EQ(fills[1].taker_order_id, 3u);
    EXPECT_EQ(fills[1].price, 100);
    EXPECT_EQ(fills[1].qty, 5);

    // Order 2 remaining qty = 15
    EXPECT_EQ(book.volume_at_price(Side::Buy, 100), 15);
    EXPECT_EQ(book.find_order(1), std::nullopt);
    auto ord2 = book.find_order(2);
    ASSERT_TRUE(ord2.has_value());
    EXPECT_EQ(ord2->qty, 15);
}

TYPED_TEST(OrderBookTypedTest, MultiLevelSweep) {
    auto& book = this->book;
    // Resting asks: 100x10, 101x20, 102x30
    book.add_limit(1, Side::Sell, 100, 10, 1000);
    book.add_limit(2, Side::Sell, 101, 20, 1001);
    book.add_limit(3, Side::Sell, 102, 30, 1002);

    // Aggressive buy order sweeping levels 100, 101, and part of 102
    auto fills = book.add_limit(4, Side::Buy, 102, 40, 1003);
    ASSERT_EQ(fills.size(), 3u);

    EXPECT_EQ(fills[0].price, 100);
    EXPECT_EQ(fills[0].qty, 10);
    EXPECT_EQ(fills[0].maker_order_id, 1u);

    EXPECT_EQ(fills[1].price, 101);
    EXPECT_EQ(fills[1].qty, 20);
    EXPECT_EQ(fills[1].maker_order_id, 2u);

    EXPECT_EQ(fills[2].price, 102);
    EXPECT_EQ(fills[2].qty, 10);
    EXPECT_EQ(fills[2].maker_order_id, 3u);

    EXPECT_EQ(book.best_ask(), 102);
    EXPECT_EQ(book.volume_at_price(Side::Sell, 102), 20);
    EXPECT_EQ(book.resting_order_count(), 1u);
}

TYPED_TEST(OrderBookTypedTest, MarketOrderThinBook) {
    auto& book = this->book;
    book.add_limit(1, Side::Sell, 100, 10, 1000);

    // Market order for 25 lots on thin book (only 10 lots available)
    auto fills = book.add_market(2, Side::Buy, 25, 1001);
    ASSERT_EQ(fills.size(), 1u);
    EXPECT_EQ(fills[0].qty, 10);
    EXPECT_EQ(fills[0].price, 100);

    // Unfilled market order quantity does not rest on the book
    EXPECT_FALSE(book.has_ask());
    EXPECT_FALSE(book.has_bid());
    EXPECT_EQ(book.resting_order_count(), 0u);
}

TYPED_TEST(OrderBookTypedTest, CancelOperations) {
    auto& book = this->book;
    book.add_limit(1, Side::Buy, 100, 10, 1000);
    book.add_limit(2, Side::Buy, 99, 20, 1001);

    // Cancel existing resting order
    EXPECT_TRUE(book.cancel(1));
    EXPECT_EQ(book.best_bid(), 99);
    EXPECT_EQ(book.volume_at_price(Side::Buy, 100), 0);
    EXPECT_EQ(book.resting_order_count(), 1u);

    // Cancel already cancelled / missing order
    EXPECT_FALSE(book.cancel(1));
    EXPECT_FALSE(book.cancel(9999));

    // Cancel after full fill
    book.add_limit(3, Side::Sell, 99, 20, 1002);
    EXPECT_FALSE(book.cancel(2)); // order 2 was filled
}

TYPED_TEST(OrderBookTypedTest, ModifySemantics) {
    auto& book = this->book;
    book.add_limit(1, Side::Buy, 100, 20, 1000);
    book.add_limit(2, Side::Buy, 100, 30, 1001);

    // Reduce qty: keeps queue position ahead of order 2
    EXPECT_TRUE(book.modify(1, 10, 1002));
    EXPECT_EQ(book.volume_at_price(Side::Buy, 100), 40);
    auto info1 = book.find_order(1);
    ASSERT_TRUE(info1.has_value());
    EXPECT_EQ(info1->qty, 10);

    // Match 15 lots: order 1 should fill completely (10 lots), then order 2 for 5 lots
    auto fills = book.add_limit(3, Side::Sell, 100, 15, 1003);
    ASSERT_EQ(fills.size(), 2u);
    EXPECT_EQ(fills[0].maker_order_id, 1u);
    EXPECT_EQ(fills[0].qty, 10);
    EXPECT_EQ(fills[1].maker_order_id, 2u);
    EXPECT_EQ(fills[1].qty, 5);

    // Increase qty on order 2: loses priority (re-added to tail)
    book.add_limit(4, Side::Buy, 100, 10, 1004); // now ahead of modified 2
    EXPECT_TRUE(book.modify(2, 50, 1005));

    // Match against 100: order 4 should fill first, then order 2
    fills = book.add_limit(5, Side::Sell, 100, 20, 1006);
    ASSERT_EQ(fills.size(), 2u);
    EXPECT_EQ(fills[0].maker_order_id, 4u);
    EXPECT_EQ(fills[0].qty, 10);
    EXPECT_EQ(fills[1].maker_order_id, 2u);
    EXPECT_EQ(fills[1].qty, 10);

    // Modify to zero cancels order
    EXPECT_TRUE(book.modify(2, 0, 1007));
    EXPECT_EQ(book.find_order(2), std::nullopt);
    EXPECT_EQ(book.resting_order_count(), 0u);
}

TYPED_TEST(OrderBookTypedTest, InvalidInputsRejection) {
    auto& book = this->book;
    // Zero or negative qty
    auto fills1 = book.add_limit(1, Side::Buy, 100, 0, 1000);
    EXPECT_TRUE(fills1.empty());
    EXPECT_EQ(book.resting_order_count(), 0u);

    auto fills2 = book.add_limit(2, Side::Buy, 100, -10, 1000);
    EXPECT_TRUE(fills2.empty());
    EXPECT_EQ(book.resting_order_count(), 0u);

    // Zero or negative price
    auto fills3 = book.add_limit(3, Side::Buy, 0, 10, 1000);
    EXPECT_TRUE(fills3.empty());
    EXPECT_EQ(book.resting_order_count(), 0u);

    // Duplicate ID
    book.add_limit(10, Side::Buy, 100, 10, 1000);
    EXPECT_EQ(book.resting_order_count(), 1u);
    book.add_limit(10, Side::Buy, 101, 20, 1001); // rejected
    EXPECT_EQ(book.resting_order_count(), 1u);
    EXPECT_EQ(book.volume_at_price(Side::Buy, 101), 0);
}

TYPED_TEST(OrderBookTypedTest, DepthQuery) {
    auto& book = this->book;
    book.add_limit(1, Side::Buy, 100, 10, 1000);
    book.add_limit(2, Side::Buy, 98, 20, 1001);
    book.add_limit(3, Side::Buy, 96, 30, 1002);
    book.add_limit(4, Side::Buy, 94, 40, 1003);

    auto depths = book.depth(Side::Buy, 3);
    ASSERT_EQ(depths.size(), 3u);
    EXPECT_EQ(depths[0].price, 100);
    EXPECT_EQ(depths[0].total_qty, 10);
    EXPECT_EQ(depths[1].price, 98);
    EXPECT_EQ(depths[1].total_qty, 20);
    EXPECT_EQ(depths[2].price, 96);
    EXPECT_EQ(depths[2].total_qty, 30);
}

// Parity test: verify OrderBookFlat and OrderBookMap produce identical results
TEST(OrderBookDifferential, FlatVsMapEquivalence) {
    OrderBookMap map_book;
    OrderBookFlat flat_book;

    std::mt19937_64 rng(42);
    std::uniform_int_distribution<int> op_dist(0, 9);
    std::uniform_int_distribution<int64_t> price_dist(1000, 1100);
    std::uniform_int_distribution<int64_t> qty_dist(1, 50);

    OrderId next_id = 1;
    std::vector<OrderId> active_ids;

    for (int step = 0; step < 20000; ++step) {
        int op = op_dist(rng);
        Timestamp ts = step * 1000;

        if (op < 6 || active_ids.empty()) {
            // Add limit order
            OrderId id = next_id++;
            Side side = (rng() % 2 == 0) ? Side::Buy : Side::Sell;
            Price price = price_dist(rng);
            Qty qty = qty_dist(rng);

            auto fills_map = map_book.add_limit(id, side, price, qty, ts);
            auto fills_flat = flat_book.add_limit(id, side, price, qty, ts);

            ASSERT_EQ(fills_map.size(), fills_flat.size());
            for (size_t i = 0; i < fills_map.size(); ++i) {
                EXPECT_EQ(fills_map[i], fills_flat[i]);
            }
            if (map_book.find_order(id).has_value()) {
                active_ids.push_back(id);
            }
        } else if (op < 8) {
            // Cancel order
            size_t idx = rng() % active_ids.size();
            OrderId id = active_ids[idx];
            active_ids.erase(active_ids.begin() + static_cast<ptrdiff_t>(idx));

            bool c_map = map_book.cancel(id);
            bool c_flat = flat_book.cancel(id);
            EXPECT_EQ(c_map, c_flat);
        } else if (op == 8) {
            // Modify order
            size_t idx = rng() % active_ids.size();
            OrderId id = active_ids[idx];
            Qty new_qty = qty_dist(rng);

            bool m_map = map_book.modify(id, new_qty, ts);
            bool m_flat = flat_book.modify(id, new_qty, ts);
            EXPECT_EQ(m_map, m_flat);
        } else {
            // Market order
            OrderId id = next_id++;
            Side side = (rng() % 2 == 0) ? Side::Buy : Side::Sell;
            Qty qty = qty_dist(rng);

            auto fills_map = map_book.add_market(id, side, qty, ts);
            auto fills_flat = flat_book.add_market(id, side, qty, ts);

            ASSERT_EQ(fills_map.size(), fills_flat.size());
            for (size_t i = 0; i < fills_map.size(); ++i) {
                EXPECT_EQ(fills_map[i], fills_flat[i]);
            }
        }

        // Check top of book after every step
        EXPECT_EQ(map_book.best_bid(), flat_book.best_bid());
        EXPECT_EQ(map_book.best_ask(), flat_book.best_ask());
        EXPECT_EQ(map_book.spread(), flat_book.spread());
        EXPECT_EQ(map_book.resting_order_count(), flat_book.resting_order_count());

        auto d_map = map_book.depth(Side::Buy, 5);
        auto d_flat = flat_book.depth(Side::Buy, 5);
        ASSERT_EQ(d_map.size(), d_flat.size());
        for (size_t i = 0; i < d_map.size(); ++i) {
            EXPECT_EQ(d_map[i].price, d_flat[i].price);
            EXPECT_EQ(d_map[i].total_qty, d_flat[i].total_qty);
        }
    }
}
