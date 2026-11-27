#include <benchmark/benchmark.h>
#include "lob/order_book.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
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

// ============================================================================
// Operations Generator
// ============================================================================
struct Operation {
    enum Type : uint8_t { AddLimit, Cancel, Market } type;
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
    std::normal_distribution<double> price_offset(0.0, 8.0);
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

// ============================================================================
// Google Benchmark Test Cases
// ============================================================================

// 1. Realistic Mix Throughput (60/30/10)
template <typename BookType>
static void BM_Throughput_RealisticMix(benchmark::State& state) {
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

BENCHMARK_TEMPLATE(BM_Throughput_RealisticMix, OrderBookMap)->Unit(benchmark::kMillisecond);
BENCHMARK_TEMPLATE(BM_Throughput_RealisticMix, OrderBookFlat)->Unit(benchmark::kMillisecond);

// 2. Add Limit Only Throughput
template <typename BookType>
static void BM_Throughput_AddLimitOnly(benchmark::State& state) {
    const size_t N = 100'000;
    std::mt19937_64 rng(42);
    std::normal_distribution<double> price_offset(0.0, 10.0);
    Price mid = 50000;

    std::vector<Operation> ops;
    ops.reserve(N);
    for (size_t i = 1; i <= N; ++i) {
        Side side = (rng() % 2 == 0) ? Side::Buy : Side::Sell;
        int64_t offset = static_cast<int64_t>(std::abs(price_offset(rng))) + 1;
        Price price = (side == Side::Buy) ? (mid - offset) : (mid + offset);
        ops.push_back({Operation::AddLimit, static_cast<OrderId>(i), side, price, 10});
    }

    BookType book(1'500'000, 2'097'152);
    Timestamp ts = 1000;

    for (auto _ : state) {
        state.PauseTiming();
        book.clear();
        state.ResumeTiming();

        for (const auto& op : ops) {
            book.add_limit(op.id, op.side, op.price, op.qty, ts++);
        }
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations() * N));
}

BENCHMARK_TEMPLATE(BM_Throughput_AddLimitOnly, OrderBookFlat)->Unit(benchmark::kMillisecond);

// 3. Cancel Only Throughput
template <typename BookType>
static void BM_Throughput_CancelOnly(benchmark::State& state) {
    const size_t N = 50'000;
    BookType book(500'000, 1'048'576);

    for (auto _ : state) {
        state.PauseTiming();
        book.clear();
        for (size_t i = 1; i <= N; ++i) {
            book.add_limit(static_cast<OrderId>(i), Side::Buy, 50000 - static_cast<Price>(i % 100), 10, 1000);
        }
        state.ResumeTiming();

        for (size_t i = 1; i <= N; ++i) {
            book.cancel(static_cast<OrderId>(i));
        }
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations() * N));
}

BENCHMARK_TEMPLATE(BM_Throughput_CancelOnly, OrderBookFlat)->Unit(benchmark::kMillisecond);

// 4. Market Order Sweep Throughput
template <typename BookType>
static void BM_Throughput_MarketSweep(benchmark::State& state) {
    const size_t LEVELS = 100;
    BookType book(500'000, 1'048'576);

    for (auto _ : state) {
        state.PauseTiming();
        book.clear();
        for (size_t i = 1; i <= LEVELS; ++i) {
            book.add_limit(static_cast<OrderId>(i), Side::Sell, 50000 + static_cast<Price>(i), 100, 1000);
        }
        state.ResumeTiming();

        // Single market order sweeping 50 levels (5,000 lots)
        book.add_market(999999, Side::Buy, 5000, 2000);
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations() * 50));
}

BENCHMARK_TEMPLATE(BM_Throughput_MarketSweep, OrderBookFlat)->Iterations(1000)->Unit(benchmark::kMicrosecond);

// 5. Zero Allocations on Hot Path Assertion
template <typename BookType>
static void BM_ZeroAllocationsHotPath(benchmark::State& state) {
    const size_t N = 20'000;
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
            state.SkipWithError("FATAL: Hot path performed heap allocation!");
        }
    }
}

BENCHMARK_TEMPLATE(BM_ZeroAllocationsHotPath, OrderBookFlat)->Iterations(10);

// ============================================================================
// Detailed Per-Operation Latency Distribution Sampler (p50, p99, p99.9)
// ============================================================================
void run_latency_profiler(size_t total_samples = 200'000) {
    std::cout << "\n=======================================================\n";
    std::cout << "  HIGH-RESOLUTION LATENCY PROFILER (WARMUP + SAMPLING)  \n";
    std::cout << "=======================================================\n";

    OrderBook book(1'500'000, 2'097'152);
    auto ops = generate_realistic_mix(total_samples, 77777);

    // Warmup CPU caches and branch predictors
    for (size_t i = 0; i < 20'000; ++i) {
        const auto& op = ops[i];
        if (op.type == Operation::AddLimit) {
            book.add_limit(op.id, op.side, op.price, op.qty, static_cast<Timestamp>(i));
        } else if (op.type == Operation::Cancel) {
            book.cancel(op.id);
        } else {
            book.add_market(op.id, op.side, op.qty, static_cast<Timestamp>(i));
        }
    }
    book.clear();

    std::vector<int64_t> lat_add_limit;
    std::vector<int64_t> lat_cancel;
    std::vector<int64_t> lat_market;
    std::vector<int64_t> lat_all;

    lat_add_limit.reserve(total_samples);
    lat_cancel.reserve(total_samples);
    lat_market.reserve(total_samples);
    lat_all.reserve(total_samples);

    Timestamp ts = 1000;

    for (const auto& op : ops) {
        auto t0 = std::chrono::high_resolution_clock::now();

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

        auto t1 = std::chrono::high_resolution_clock::now();
        int64_t dur_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();

        lat_all.push_back(dur_ns);
        if (op.type == Operation::AddLimit) lat_add_limit.push_back(dur_ns);
        else if (op.type == Operation::Cancel) lat_cancel.push_back(dur_ns);
        else lat_market.push_back(dur_ns);
    }

    auto print_stats = [](const std::string& name, std::vector<int64_t>& data) {
        if (data.empty()) return;
        std::sort(data.begin(), data.end());
        size_t n = data.size();
        int64_t p50 = data[n * 50 / 100];
        int64_t p90 = data[n * 90 / 100];
        int64_t p99 = data[n * 99 / 100];
        int64_t p999 = data[n * 999 / 1000];
        int64_t max_lat = data.back();

        double sum = 0;
        for (auto v : data) sum += static_cast<double>(v);
        double mean = sum / static_cast<double>(n);

        std::cout << "  " << name << " (N=" << n << "):\n"
                  << "    Mean : " << mean << " ns\n"
                  << "    p50  : " << p50 << " ns\n"
                  << "    p90  : " << p90 << " ns\n"
                  << "    p99  : " << p99 << " ns\n"
                  << "    p99.9: " << p999 << " ns\n"
                  << "    Max  : " << max_lat << " ns\n\n";
    };

    print_stats("OVERALL MIX (60/30/10)", lat_all);
    print_stats("ADD LIMIT", lat_add_limit);
    print_stats("CANCEL", lat_cancel);
    print_stats("MARKET ORDER", lat_market);

    // Write raw latency samples for analyze.py to generate plots
    std::ofstream csv("results/engine_latency.csv");
    if (csv.is_open()) {
        csv << "operation,latency_ns\n";
        for (auto v : lat_add_limit) csv << "add_limit," << v << "\n";
        for (auto v : lat_cancel) csv << "cancel," << v << "\n";
        for (auto v : lat_market) csv << "market," << v << "\n";
        std::cout << "[*] Exported latency distribution samples to results/engine_latency.csv\n";
    }
}

int main(int argc, char** argv) {
    ::benchmark::Initialize(&argc, argv);
    if (::benchmark::ReportUnrecognizedArguments(argc, argv)) return 1;

    // Run Google Benchmark suite
    ::benchmark::RunSpecifiedBenchmarks();
    ::benchmark::Shutdown();

    // Run High-Resolution Latency Distribution Profiler
    run_latency_profiler(200'000);

    return 0;
}
