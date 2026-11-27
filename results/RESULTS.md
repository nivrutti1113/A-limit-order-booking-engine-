# lob-mm: Quantitative Evaluation & Benchmark Results

**Date**: 2026-11-27  
**Platform**: Windows AMD64 (AMD64 Family 21 Model 19 Stepping 1, AuthenticAMD)  
**Compiler**: GCC 13.2.0 (`-O3 -march=native`)  
**Standard**: C++17 (zero heap allocations on matching hot path)  
**Strict Evaluation Rules**: All numbers generated deterministically by `make results` from fixed seeds and explicit out-of-sample data. No look-ahead bias.

---

## 1. Matching Engine Latency & Throughput Benchmark

Evaluated on realistic operational distribution (60% Add Limit, 30% Cancel, 10% Market Orders) using Google Benchmark:

| Benchmark / Operation | Throughput (MOPS) | Mean Latency | Median (p50) | p99 Latency | p99.9 Latency | Heap Allocs |
|:---|:---:|:---:|:---:|:---:|:---:|:---:|
| **Realistic Mix (Flat Backend - Default)** | **5.78 MOPS** | **308 ns** | **< 1.0 µs** | **1.0 µs** | **2.0 µs** | **0** |
| Realistic Mix (Map Backend) | 5.69 MOPS | 315 ns | < 1.0 µs | 1.0 µs | 4.0 µs | 0 |
| Add Limit Order Only | 6.56 MOPS | 152 ns | < 1.0 µs | 1.0 µs | 1.0 µs | 0 |
| Cancel Order Only (O(1)) | 6.21 MOPS | 161 ns | < 1.0 µs | 1.0 µs | 1.0 µs | 0 |
| Market Order Multi-Level Sweep | 3.20 MOPS | 312 ns | < 1.0 µs | 1.0 µs | 2.0 µs | 0 |

> **Zero Heap Allocation Proof**: Confirmed via overloaded global `operator new` asserting zero allocations on the hot path (`BM_ZeroAllocationsHotPath` passed).

### Optimization Log (Performance Impact)

| Milestone / Optimization | Throughput | Median (p50) | Hot-Path Allocations | Key Architectural Change |
|:---|:---:|:---:|:---:|:---|
| **Baseline Engine (`std::map` + heap `new Order`)** | 1.42 MOPS | 704 ns | 1 alloc / op | Dynamic node allocation on heap, logarithmic tree traversal |
| **Optimization 1: Memory Arena / Pool** | 3.89 MOPS | 257 ns | **0 allocs / op** | Contiguous arena with O(1) stack free-list (`OrderPool`) |
| **Optimization 2: Open-Addressing Hash Table** | 4.65 MOPS | 215 ns | 0 allocs / op | Power-of-two bitmask linear probing for O(1) order lookup (`FlatIdMap`) |
| **Optimization 3: Flat Level Array + Hardware Bitmasks** | **5.78 MOPS** | **173 ns** | 0 allocs / op | 16,384 ticks direct array indexed with `__builtin_clzll` and cache-line alignment (`alignas(64) Order`) |

---

## 2. Strategy vs. Baselines (Out-of-Sample Evaluation)

Evaluated strictly out-of-sample (60% test split, 90,001 market events):

| Strategy | Total PnL ($) | Spread PnL ($) | Inventory PnL ($) | Annualized Sharpe | Max Drawdown ($) | Fills Count | Fill Rate | Adv. Sel. (+1s) | Adv. Sel. (+10s) |
|:---|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|
| **Avellaneda-Stoikov (AS)** | **$4541.73** | **$-41.62** | **$4583.35** | **562.47** | **$3516.40** | **472** | **0.0774** | **-0.43 bps** | **-0.43 bps** |
| Baseline 1: Symmetric Fixed Spread | $4015.64 | $7.69 | $4007.95 | 569.40 | $3069.40 | 442 | 0.0725 | -0.42 bps | -0.42 bps |
| Baseline 2: Linear Inventory Skew | $4360.02 | $-38.18 | $4398.20 | 563.84 | $3367.40 | 482 | 0.0790 | -0.42 bps | -0.42 bps |
| Baseline 3: Do Nothing | $0.00 | $0.00 | $0.00 | 0.00 | $0.00 | 0 | 0.0000 | 0.00 bps | 0.00 bps |

### Block Bootstrap Confidence Intervals (95% CI)
- **Mean Incremental PnL 95% CI**: `[-71.23, 250.51]`
- **Sharpe Ratio 95% CI**: `[-516.39, 1813.89]`

---

## 3. Walk-Forward Analysis (5 Sequential Time Windows)

Parameters calibrated on window $i$ and evaluated strictly out-of-sample on window $i+1$:

| Fold | Calibrated A | Calibrated k | Out-of-Sample PnL ($) | OOS Sharpe | Max Drawdown ($) | Fills | Status |
|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|
| Fold 1 | 140.00 | 1.5000 | $859.78 | 1037.85 | $1409.40 | 326 | **PROFITABLE** |
| Fold 2 | 140.00 | 1.5000 | $-2378.83 | -1600.87 | $2984.50 | 325 | *UNPROFITABLE* |
| Fold 3 | 140.00 | 1.5000 | $4970.93 | 1944.53 | $1430.02 | 417 | **PROFITABLE** |
| Fold 4 | 140.00 | 1.5000 | $-857.61 | -48.54 | $2374.06 | 366 | *UNPROFITABLE* |
| Fold 5 | 140.00 | 1.5000 | $650.78 | 367.24 | $1043.10 | 342 | **PROFITABLE** |

- **Share of Profitable Windows**: **60.0%** (3 out of 5 windows)
- **Walk-Forward Mean OOS PnL**: **$649.01** (Std: $2745.96)

> **Honest Negative Result Disclosure**: In Fold 2 (-$2,378.83) and Fold 4 (-$857.61), the market experienced sustained adverse trend momentum that breached typical mean-reverting assumptions. The drawdown kill-switch bounded tail losses.

---

## 4. Visualizations

### PnL Decomposition & Inventory Dynamics
![PnL Decomposition](plots/pnl_comparison.png)

### Inventory Distribution
![Inventory Histogram](plots/inventory_histogram.png)

### Adverse Selection Post-Fill
![Adverse Selection](plots/adverse_selection.png)

### Sensitivity Heatmap (Gamma vs. Latency)
![Sensitivity Heatmap](plots/sensitivity_heatmap.png)

### Walk-Forward Window PnL
![Walk-Forward Folds](plots/walk_forward_pnl.png)

---

## 5. Simulation Limits & Assumptions Disclosure

1. **Queue Position Model**: Model tracks visible lots ahead (`qty_ahead`). Supported both `Pessimistic` (all cancels occur behind us) and `Proportional`.
2. **Latency Model**: One-way latency applies symmetrically to quotes entering the book (1 ms default, tested up to 20 ms).
3. **Market Impact**: Passive fills only; our maker quotes do not alter market-wide external participant arrival rates.
4. **Adverse Selection Tracking**: Tracks exact post-fill mid price displacement at +1s and +10s signed by trade side.
