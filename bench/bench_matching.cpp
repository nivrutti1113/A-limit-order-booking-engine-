#include <benchmark/benchmark.h>
#include "lob/order_book.hpp"
#include <atomic>
#include <cstdlib>
#include <new>
#include <random>
#include <vector>

using namespace lob;

// ============================================================================
// Allocation Tracker (prove ZERO heap allocations on the hot path)
// ============================================================================
static std::atomic<int64_t> g_alloc_count{0};
static std::atomic<bool> g_track_allocs{false};

void* operator new(std::size_t size) {
    if (g_track_allocs.load(std::memory_order_relaxed)) {
        g_alloc_count.fetch_add(1, std::memory_order_relaxed);
    }
    void* p = std::malloc(size);
    if (!p) throw std::bad_alloc();
    return p;
}

void operator delete(void* p) noexcept {
    std::free(p);
}

void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}

struct Operation {
    enum Type { AddLimit, Cancel, Market } type;
    OrderId id;
    Side side;
    Price price;
    Qty qty;
};

static std::vector<Operation> generate_realistic_mix(size_t n, uint64_t seed = 42) {
    std::vector<Operation> ops;
    ops.reserve(n);
    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    std::normal_distribution<double> price_offset(0.0, 5.0);
    std::uniform_int_distribution<int64_t> qty_dist(1, 20);

    Price mid = 50000;
    OrderId next_id = 1;
    std::vector<OrderId> active_orders;
    active_orders.reserve(n / 2);

    for (size_t i = 0; i < n; ++i) {
        double r = u(rng);
        if (r < 0.60 || active_orders.empty()) {
            // 60% Add Limit near touch
            OrderId id = next_id++;
            Side side = (u(rng) < 0.5) ? Side::Buy : Side::Sell;
            int64_t offset = static_cast<int64_t>(std::abs(price_offset(rng))) + 1;
            Price price = (side == Side::Buy) ? (mid - offset) : (mid + offset);
            Qty qty = qty_dist(rng);
            ops.push_back({Operation::AddLimit, id, side, price, qty});
            active_orders.push_back(id);
        } else if (r < 0.90) {
            // 30% Cancel
            size_t idx = rng() % active_orders.size();
            OrderId id = active_orders[idx];
            active_orders[idx] = active_orders.back();
            active_orders.pop_back();
            ops.push_back({Operation::Cancel, id, Side::Buy, 0, 0});
        } else {
            // 10% Market Order
            OrderId id = next_id++;
            Side side = (u(rng) < 0.5) ? Side::Buy : Side::Sell;
            Qty qty = qty_dist(rng);
            ops.push_back({Operation::Market, id, side, 0, qty});
        }
    }
    return ops;
}

template <typename BookType>
static void BM_RealisticMix(benchmark::State& state) {
    const size_t N = 100'000;
    auto ops = generate_realistic_mix(N, 12345);

    BookType book(1'500'000, 2'097'152);
    Timestamp ts = 1000;

    for (auto _ : state) {
        state.PauseTiming();
        book.clear();
        state.ResumeTiming();

        for (const auto& op : ops) {
            switch (op.type) {
                case Operation::AddLimit:
                    book.add_limit(op.id, op.side, op.price, op.qty, ts++);
                    break;
                case Operation::Cancel:
                    book.cancel(op.id);
                    break;
                case Operation::Market:
                    book.add_market(op.id, op.side, op.qty, ts++);
                    break;
            }
        }
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations() * N));
}

BENCHMARK_TEMPLATE(BM_RealisticMix, OrderBookMap)->Unit(benchmark::kMillisecond);
BENCHMARK_TEMPLATE(BM_RealisticMix, OrderBookFlat)->Unit(benchmark::kMillisecond);

template <typename BookType>
static void BM_ZeroAllocationsHotPath(benchmark::State& state) {
    const size_t N = 10'000;
    auto ops = generate_realistic_mix(N, 9999);

    BookType book(500'000, 1'048'576);
    Timestamp ts = 1000;

    for (auto _ : state) {
        book.clear();
        g_alloc_count.store(0);
        g_track_allocs.store(true, std::memory_order_seq_cst);

        for (const auto& op : ops) {
            switch (op.type) {
                case Operation::AddLimit:
                    book.add_limit(op.id, op.side, op.price, op.qty, ts++);
                    break;
                case Operation::Cancel:
                    book.cancel(op.id);
                    break;
                case Operation::Market:
                    book.add_market(op.id, op.side, op.qty, ts++);
                    break;
            }
        }

        g_track_allocs.store(false, std::memory_order_seq_cst);
        int64_t allocs = g_alloc_count.load();
        benchmark::DoNotOptimize(allocs);
        if (allocs != 0) {
            state.SkipWithError("Hot path performed heap allocation!");
        }
    }
}

BENCHMARK_TEMPLATE(BM_ZeroAllocationsHotPath, OrderBookFlat);

BENCHMARK_MAIN();
