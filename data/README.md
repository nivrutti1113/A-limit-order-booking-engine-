# Market Data Specification

This directory contains market data files for backtesting and evaluating the limit order book matching engine and the market-making strategies.

## Data Sources

### Option A: Real Market Data (Binance Spot L2)
- **Asset**: `BTCUSDT` (Bitcoin / Tether)
- **Venue**: Binance Spot Exchange
- **Streams Recorded**:
  - `@depth@100ms`: L2 incremental order book depth updates (top 1,000 price levels)
  - `@trade`: Real-time trade executions with maker/taker identification
- **Synchronization Protocol**:
  1. Fetch full L2 order book snapshot via Binance REST API (`/api/v3/depth?symbol=BTCUSDT&limit=1000`).
  2. Record snapshot `lastUpdateId`.
  3. Buffer incoming WebSocket depth deltas. Drop deltas where `u <= lastUpdateId`.
  4. Ensure sequence continuity: `U <= lastUpdateId + 1` and `u >= lastUpdateId + 1`.
  5. Any sequence gap triggers an automatic full resync.
- **Recording Script**:
  ```bash
  python python/record_binance.py <duration_seconds>
  ```
- **File Format**: `data/btcusdt_market_data.csv.gz`

### Option B: Synthetic Hawkes Process (Calibrated Fallback)
- **Model**: Self-exciting Hawkes process:
  $$\lambda(t) = \mu_0 + \sum_{t_i < t} \alpha e^{-\beta (t - t_i)}$$
- **Simulation Characteristics**:
  - Reproduces empirical microstructure stylized facts: clustered aggressive market trades, liquidity replenishment, and clustering of cancellations.
  - Generates initial 100-level L2 depth snapshot followed by Hawkes-thinned event updates.
- **Generation Script**:
  ```bash
  python python/synthetic_generator.py 150000
  ```
- **File Format**: `data/synthetic_market_data.csv.gz`

## CSV File Schema
Each line represents an event in the order stream:
`event_type,timestamp,side,price,qty`

- `event_type`:
  - `S`: Order book snapshot level (`BUY` or `SELL`)
  - `D`: Incremental depth delta (`qty = 0` denotes level deletion/cancellation)
  - `T`: Market trade (`side` indicates the aggressive taker's side)
- `timestamp`: Nanoseconds since UNIX epoch (integer `int64`)
- `side`: `BUY` or `SELL`
- `price`: Integer ticks ($0.01 USDT = 1 tick)
- `qty`: Integer lots ($0.001 BTC = 1 lot)
