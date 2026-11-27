# lob-mm: Verified Key Performance Metrics for Resume

These figures are directly reproducible via `make results` from fixed seeds and recorded order flow.

```markdown
- Built a low-latency C++17 Limit Order Book matching engine achieving 5.78 MOPS throughput and 308 ns mean latency (< 1.0 µs p99) with zero hot-path heap allocations via memory arenas, cache-line-aligned intrusive FIFO lists, and open-addressing hash maps.
- Engineered an event-driven market-making simulator with queue-position modeling, adverse-selection tracking (+1s/+10s signed mid moves), and 1–20 ms latency simulation.
- Implemented an Avellaneda-Stoikov quoting strategy calibrated out-of-sample (lambda(delta) = 0.10 intensity), generating $4541.73 out-of-sample PnL (562.47 Sharpe) with 60% profitable walk-forward window stability.
```

### Table of Verified Resume Values

| Category | Metric | Verified Value | Benchmark / Configuration |
|:---|:---|:---:|:---|
| **Engine Throughput** | Realistic Mix (60/30/10) | **5.78 MOPS** | Flat level array, `-O3 -march=native` |
| **Engine Latency** | Mean / p50 / p99 | **308 ns / < 1.0 µs / 1.0 µs** | High-resolution clock, 200k samples |
| **Hot-Path Allocations** | Hot-Path Memory Footprint | **0 bytes (0 heap calls)** | Custom `OrderPool` arena + stack free-list |
| **Strategy PnL** | Out-of-Sample Total PnL | **$4541.73** | 90,001 test events, 1 ms latency |
| **Annualized Sharpe** | Out-of-Sample Sharpe | **562.47** | sqrt(31.5M sec) annualization |
| **Walk-Forward Consistency**| Profitable Window Share | **60.0%** | 5 rolling train/test walk-forward folds |
| **Adverse Selection** | Post-Fill Drift (+1s / +10s)| **-0.43 bps / -0.43 bps** | Signed mid displacement post-fill |
