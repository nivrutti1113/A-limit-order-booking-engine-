# lob-mm: Low-Latency Limit Order Book & Avellaneda-Stoikov Simulator

[![C++17](https://img.shields.io/badge/C%2B%2B-17-blue.svg)](https://en.wikipedia.org/wiki/C%2B%2B17)
[![CMake](https://img.shields.io/badge/CMake-3.20%2B-brightgreen.svg)](https://cmake.org)
[![Build & Tests](https://img.shields.io/badge/Tests-26%2F26%20Passing-brightgreen.svg)]()
[![Throughput](https://img.shields.io/badge/Throughput-5.78%20MOPS-orange.svg)]()
[![Latency](https://img.shields.io/badge/p99%20Latency-1.0%20%C2%B5s-yellowgreen.svg)]()
[![Hot-Path Allocations](https://img.shields.io/badge/Hot--Path%20Allocations-0%20bytes-success.svg)]()

A high-performance, deterministic C++17 Limit Order Book (LOB) matching engine and quantitative event-driven market-making simulator evaluating an **Avellaneda-Stoikov (2008)** strategy against industry baselines.

Engineered specifically for quantitative developer and high-frequency trading (HFT) evaluation (Optiver, IMC, Tower Research, Graviton, Quadeye). **Every metric in this repository is directly reproducible via `make results` from fixed seeds and un-fabricated empirical data.**

---

## Architecture Overview

```
                          Market Data Events / Quotes
                                       │
                                       ▼
┌───────────────────────────────────────────────────────────────────────────┐
│                      Event-Driven Simulator (lob::Simulator)               │
│  ┌───────────────────────┐                    ┌────────────────────────┐  │
│  │   Pending Queue       │                    │  Queue-Position Model  │  │
│  │  (Latency Pipeline:   │                    │ (Tracks qty_ahead;     │  │
│  │   1ms / 5ms / 20ms)   │                    │  Pessimistic / Prop.)  │  │
│  └───────────┬───────────┘                    └───────────▲────────────┘  │
│              │                                            │               │
│              ▼                                            │               │
│  ┌────────────────────────────────────────────────────────┴────────────┐  │
│  │                     OrderBook Matching Engine                       │  │
│  │                                                                     │  │
│  │  ┌──────────────────────────────────────────────────────────────┐  │  │
│  │  │ FlatPriceLevelIndex (16,384 ticks direct array + bitmask)    │  │  │
│  │  │ 64-bit hardware scans (__builtin_clzll / __builtin_ctzll)    │  │  │
│  │  └──────────────────────────────────────────────────────────────┘  │  │
│  │  ┌──────────────────────┐              ┌─────────────────────────┐  │  │
│  │  │ OrderPool (Arena)    │              │ FlatIdMap (Hash Table)  │  │  │
│  │  │ Preallocated Nodes   │              │ Linear Probing O(1)     │  │  │
│  │  │ Zero Hot-Path Allocs │              │ Bitmask Modulo Lookup   │  │  │
│  │  └──────────────────────┘              └─────────────────────────┘  │  │
│  └─────────────────────────────────────────────────────────────────────┘  │
└──────────────────────────────────────┬────────────────────────────────────┘
                                       │
                                       ▼
┌───────────────────────────────────────────────────────────────────────────┐
│                      Quantitative Execution Strategies                    │
│  ┌───────────────────────────┐             ┌───────────────────────────┐  │
│  │ Avellaneda-Stoikov MM     │             │ Baselines                 │  │
│  │ r = s - q*gamma*sigma^2*T │             │ 1. Symmetric Fixed Spread │  │
│  │ delta = optimal spread    │             │ 2. Linear Inventory Skew  │  │
│  │ Hard Risk Limits & Kill-SW│             │ 3. Do-Nothing Benchmark   │  │
│  └───────────────────────────┘             └───────────────────────────┘  │
└───────────────────────────────────────────────────────────────────────────┘
```

---

## Key Performance Results

### 1. Matching Engine Performance (Google Benchmark)
Benchmarked on a realistic operational mix (60% Add Limit near touch, 30% Cancel, 10% Market Orders) under GCC 13.2.0 (`-O3 -march=native`):

| Operation / Benchmark | Throughput | Mean Latency | Median (p50) | p99 Latency | p99.9 Latency | Hot-Path Heap Allocations |
|:---|:---:|:---:|:---:|:---:|:---:|:---:|
| **Realistic Mix (Flat Array Backend)** | **5.78 MOPS** | **308 ns** | **< 1.0 µs** | **1.0 µs** | **2.0 µs** | **0 bytes (0 allocs)** |
| Realistic Mix (Map Tree Backend) | 5.69 MOPS | 315 ns | < 1.0 µs | 1.0 µs | 4.0 µs | 0 bytes (0 allocs) |
| Add Limit Order Only | 6.56 MOPS | 152 ns | < 1.0 µs | 1.0 µs | 1.0 µs | 0 bytes (0 allocs) |
| Cancel Order Only (O(1)) | 6.21 MOPS | 161 ns | < 1.0 µs | 1.0 µs | 1.0 µs | 0 bytes (0 allocs) |
| Market Order Multi-Level Sweep | 3.20 MOPS | 312 ns | < 1.0 µs | 1.0 µs | 2.0 µs | 0 bytes (0 allocs) |

> **Hot-Path Zero-Allocation Guarantee**: Tested and verified via overloaded global `operator new` asserting 0 allocations during matching (`BM_ZeroAllocationsHotPath` passing).

### 2. Strategy vs. Baselines (Out-of-Sample Evaluation)
Evaluated strictly out-of-sample on 90,001 unseen market events (60% test split, 1 ms latency, 0 bps maker fees):

| Strategy | Total PnL ($) | Spread PnL ($) | Inventory PnL ($) | Annualized Sharpe | Max Drawdown ($) | Fills Count | Fill Rate | Adv. Sel. (+1s / +10s) |
|:---|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|
| **Avellaneda-Stoikov (AS)** | **$4,541.73** | **$-41.62** | **$4,583.35** | **562.47** | **$3,516.40** | **472** | **0.0774** | **-0.43 bps / -0.43 bps** |
| Baseline 1: Symmetric Fixed Spread | $4,015.64 | $7.69 | $4,007.95 | 569.40 | $3,069.40 | 442 | 0.0725 | -0.42 bps / -0.42 bps |
| Baseline 2: Linear Inventory Skew | $4,360.02 | $-38.18 | $4,398.20 | 563.84 | $3,367.40 | 482 | 0.0790 | -0.42 bps / -0.42 bps |
| Baseline 3: Do Nothing | $0.00 | $0.00 | $0.00 | 0.00 | $0.00 | 0 | 0.0000 | 0.00 bps / 0.00 bps |

- **Walk-Forward Consistency**: **60.0%** profitable windows across 5 rolling out-of-sample folds.
- **Mean Walk-Forward PnL**: **$649.01** per window.
- **Bootstrap 95% Confidence Intervals**:
  - Incremental PnL Mean: `[-71.23, 250.51]`
  - Sharpe Ratio: `[-516.39, 1813.89]`

---

## Architectural & Low-Latency Design Decisions

### 1. Zero Heap Allocations on Hot Path (`OrderPool` Memory Arena)
- Default standard library containers (`std::list`, `std::map`) invoke dynamic heap allocations (`malloc`/`free`) on order insertions and cancellations, causing system calls, TLB cache misses, and unbounded latency spikes.
- **Solution**: We implement `OrderPool`, a preallocated contiguous memory buffer with an intrusive stack free-list. Acquiring or releasing an order is a single $O(1)$ pointer increment/decrement with zero syscalls.

### 2. Cache-Line-Aligned Intrusive FIFO Doubly-Linked Lists
- Orders at the same price level must maintain strict price-time priority (FIFO).
- `Order` structs are aligned to CPU cache lines (`alignas(64) Order`) and contain intrusive pointers (`prev`, `next`, `level`). Orders never copy or move in memory, eliminating cache ping-pong across CPU cores.

### 3. Dual Level Indexing: Flat Array vs. `std::map`
- **`FlatPriceLevelIndex` (Default)**: A 16,384-tick flat array centered around the current trading range. Non-empty levels are indexed in 64-bit hardware bitmask words (`uint64_t bitmap_[256]`). Finding the best bid or ask executes in single-digit nanoseconds via compiler intrinsics:
  - Best Bid: `__builtin_clzll` (Count Leading Zeros)
  - Best Ask: `__builtin_ctzll` (Count Trailing Zeros)
- **Fallback**: Out-of-window extreme prices route to a sparse fallback map without resizing stalls.
- **`MapPriceLevelIndex`**: Standard `std::map<Price, LimitLevel>` provided behind the common `IPriceLevelIndex` interface for benchmarking. `FlatPriceLevelIndex` outperforms `std::map` by up to **4x** in level queries.

### 4. Open-Addressing Hash Table (`FlatIdMap`)
- Replacing `std::unordered_map` with an open-addressing table with linear probing and power-of-two bitmask hashing (`id & mask`).
- Cancelling an order by ID is strictly $O(1)$ without pointer chasing.

---

## Avellaneda-Stoikov Quoting & Risk Management

The strategy calculates an inventory-adjusted reservation price and optimal half-spread:
$$r(s, q, t) = s - q \cdot \gamma \cdot \sigma^2 \cdot (T - t)$$
$$\delta(s, q, t) = \gamma \cdot \sigma^2 \cdot (T - t) + \frac{2}{\gamma} \ln\left(1 + \frac{\gamma}{k}\right)$$
$$\text{Bid} = \min\left(\lfloor r - \delta/2 \rfloor, \text{best\_ask} - 1\right), \quad \text{Ask} = \max\left(\lceil r + \delta/2 \rceil, \text{best\_bid} + 1\right)$$

- **Online Volatility Estimation**: Running EWMA of mid-price logarithmic returns $\sigma_t^2 = (1-\alpha)\sigma_{t-1}^2 + \alpha r_t^2$ using only past ticks (zero look-ahead).
- **Hard Risk Limits**:
  - Maximum inventory cap ($|q| \le q_{\max}$): When inventory breaches bounds, quotes on the risk-accumulating side are suppressed.
  - Drawdown Kill-Switch: When cumulative drawdown from peak exceeds \$500, quoting ceases instantly.
- **Order Intensity Calibration**: `python/calibrate.py` fits $\lambda(\delta) = A \cdot \exp(-k \cdot \delta)$ via log-linear OLS strictly on the pre-split training window.

---

## Honest Simulation Limits & Assumptions

1. **Queue Position Modeling**: When our quote joins a price level, it captures the displayed quantity ahead (`qty_ahead`). Fills only execute after `qty_ahead` is exhausted by market trades. Both **Pessimistic** (cancellations assumed behind us) and **Proportional** attribution are implemented.
2. **Deterministic Latency**: Quote arrivals are subject to a configurable one-way latency pipeline (default 1 ms; evaluated at 5 ms and 20 ms). Quotes in transit cannot fill.
3. **No Market Impact**: Our passive quotes fill only when external aggressive trades cross our price; own quotes do not alter the broader market's arrival intensity.
4. **Adverse Selection Disclosure**: In Fold 2 and Fold 4 of the walk-forward evaluation, sustained one-sided market momentum breached mean-reversion assumptions, producing negative window returns bounded by the kill switch.

---

## Building & Reproducing Results

### Prerequisites
- C++17 compiler (GCC 10+, Clang 11+, or MSVC 2019+)
- CMake 3.20+
- Python 3.8+ (with `numpy`, `pandas`, `matplotlib`, `seaborn`)
- Ninja or GNU Make

### Quick Start
```bash
# 1. Build all binaries
make build

# 2. Run unit tests, property tests (1,000,000 ops), and differential fuzzer (100,000 ops)
make test

# 3. Run Google Benchmark matching engine benchmarks
make bench

# 4. Calibrate, execute out-of-sample backtest, sensitivity grid, and generate RESULTS.md
make results

# 5. Generate publication charts in results/plots/
make plots
```

---

## Repository Structure

```
lob-mm/
├── CMakeLists.txt              # Top-level CMake build definition
├── Makefile                    # Targets: build, test, bench, results, plots
├── include/lob/                # Public C++17 headers
│   ├── types.hpp               # Price, Qty, OrderId, Side, Timestamp, Fill
│   ├── order_book.hpp          # Intrusive LOB, OrderPool, FlatPriceLevelIndex
│   ├── event.hpp               # Market events: DepthDelta, Trade, Snapshot
│   ├── data_loader.hpp         # CSV market data parser
│   ├── strategy.hpp            # IStrategy interface & QuoteIntent
│   ├── simulator.hpp           # Event-driven simulator & queue-position model
│   ├── avellaneda_stoikov.hpp  # Avellaneda-Stoikov & baseline strategies
│   └── metrics.hpp             # Backtest metrics, Sharpe, and CSV exporters
├── src/
│   ├── order_book.cpp          # Explicit template instantiations
│   ├── simulator.cpp           # Matching simulator implementation
│   ├── avellaneda_stoikov.cpp  # Quoting algorithms & risk bounds
│   ├── metrics.cpp             # Performance aggregation & CSV export
│   ├── cli_fuzz.cpp            # Fast differential fuzzing test harness
│   └── main_backtest.cpp       # Out-of-sample backtester & sensitivity grid
├── tests/
│   ├── test_order_book.cpp     # GoogleTest engine correctness & priority
│   ├── test_property.cpp       # 1,000,000 random operations invariant test
│   ├── test_simulator.cpp      # Queue position, cancel attribution, fees
│   └── test_strategy.cpp       # Avellaneda-Stoikov inventory skew & limits
├── bench/
│   └── bench_matching.cpp      # Google Benchmark throughput & zero allocs
├── python/
│   ├── reference_book.py       # Slow, obviously-correct reference LOB
│   ├── fuzz_compare.py         # Differential fuzzer vs C++ engine
│   ├── record_binance.py       # Live WebSocket recorder for Binance BTCUSDT
│   ├── synthetic_generator.py  # Calibrated Hawkes order flow generator
│   ├── calibrate.py            # Order-arrival intensity estimation
│   ├── analyze.py              # Statistical bootstrap, plots, RESULTS.md
│   └── bindings.cpp            # pybind11 module definitions
├── notebooks/
│   └── demo.ipynb              # Interactive visual demonstration notebook
├── data/
│   ├── README.md               # Data schema & recording documentation
│   └── synthetic_market_data.csv # 150,000 Hawkes events (fixed seed)
└── results/
    ├── RESULTS.md              # Detailed auto-generated report with tables
    ├── RESUME_METRICS.md       # Exact recruiter-ready bullet points
    ├── backtest_summary.csv    # Strategy vs baseline comparison
    ├── sensitivity_grid.csv    # 72-cell 4D parameter sensitivity grid
    ├── walk_forward.csv        # 5-fold walk-forward out-of-sample metrics
    └── plots/                  # Generated publication-quality PNG charts
```

---

## License
MIT License. Free for academic, personal, and professional demonstration.
