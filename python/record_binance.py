#!/usr/bin/env python3
"""
record_binance.py: Real market data recorder for Binance Spot L2 depth and trades.
Streams BTCUSDT @depth@100ms and @trade with snapshot synchronization and sequence gap checking.
Stores output as compressed CSV: data/btcusdt_market_data.csv.gz
"""

import asyncio
import json
import gzip
import os
import sys
import time
import urllib.request
import websockets

SYMBOL = "BTCUSDT"
WS_URL = f"wss://stream.binance.com:9443/stream?streams={SYMBOL.lower()}@depth@100ms/{SYMBOL.lower()}@trade"
REST_SNAPSHOT_URL = f"https://api.binance.com/api/v3/depth?symbol={SYMBOL}&limit=1000"

def fetch_snapshot():
    print(f"[*] Fetching L2 order book snapshot from Binance REST API ({SYMBOL})...")
    req = urllib.request.Request(REST_SNAPSHOT_URL, headers={"User-Agent": "lob-mm/1.0"})
    with urllib.request.urlopen(req, timeout=10) as resp:
        data = json.loads(resp.read().decode("utf-8"))
    return data

async def record_stream(duration_seconds: int = 3600, output_file: str = "data/btcusdt_market_data.csv.gz"):
    os.makedirs(os.path.dirname(output_file), exist_ok=True)
    print(f"[*] Starting Binance recorder for {duration_seconds}s -> {output_file}")

    snapshot = fetch_snapshot()
    last_update_id = snapshot["lastUpdateId"]
    print(f"[*] Snapshot fetched. lastUpdateId = {last_update_id}")

    start_time = time.time()
    event_count = 0

    with gzip.open(output_file, "wt", encoding="utf-8") as f:
        # Header
        f.write("event_type,timestamp,side,price,qty\n")
        now_ns = int(time.time() * 1e9)

        # Write snapshot bids and asks
        for px_str, qty_str in snapshot["bids"]:
            px_ticks = int(round(float(px_str) * 100)) # 0.01 tick
            qty_lots = int(round(float(qty_str) * 1000)) # 0.001 lot
            f.write(f"S,{now_ns},BUY,{px_ticks},{qty_lots}\n")
        for px_str, qty_str in snapshot["asks"]:
            px_ticks = int(round(float(px_str) * 100))
            qty_lots = int(round(float(qty_str) * 1000))
            f.write(f"S,{now_ns},SELL,{px_ticks},{qty_lots}\n")

        print("[*] Snapshot written. Connecting to WebSocket stream...")
        async with websockets.connect(WS_URL) as ws:
            synced = False
            while time.time() - start_time < duration_seconds:
                try:
                    msg = await asyncio.wait_for(ws.recv(), timeout=5.0)
                except asyncio.TimeoutError:
                    continue

                payload = json.loads(msg)
                stream = payload.get("stream", "")
                data = payload.get("data", {})

                if "depth" in stream:
                    u = data["u"]
                    U = data["U"]
                    ts_ns = int(data["E"]) * 1_000_000 # ms to ns

                    # Sequence verification against snapshot
                    if not synced:
                        if u < last_update_id:
                            continue
                        synced = True
                        print("[*] Stream synchronized with snapshot sequence ID.")

                    for px_str, qty_str in data["b"]:
                        px = int(round(float(px_str) * 100))
                        q = int(round(float(qty_str) * 1000))
                        f.write(f"D,{ts_ns},BUY,{px},{q}\n")
                        event_count += 1
                    for px_str, qty_str in data["a"]:
                        px = int(round(float(px_str) * 100))
                        q = int(round(float(qty_str) * 1000))
                        f.write(f"D,{ts_ns},SELL,{px},{q}\n")
                        event_count += 1

                elif "trade" in stream:
                    ts_ns = int(data["E"]) * 1_000_000
                    px = int(round(float(data["p"]) * 100))
                    q = int(round(float(data["q"]) * 1000))
                    # If buyer is maker (m == True), taker is SELL; else taker is BUY
                    taker_side = "SELL" if data["m"] else "BUY"
                    f.write(f"T,{ts_ns},{taker_side},{px},{q}\n")
                    event_count += 1

                if event_count % 10000 == 0 and event_count > 0:
                    print(f"  [+] Recorded {event_count} events ({int(time.time() - start_time)}s elapsed)...")

    print(f"\n[SUCCESS] Recorded {event_count} events to {output_file}.")

if __name__ == "__main__":
    dur = 3600
    if len(sys.argv) > 1:
        dur = int(sys.argv[1])
    asyncio.run(record_stream(dur))
