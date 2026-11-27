#!/usr/bin/env python3
"""
synthetic_generator.py: Calibrated Hawkes process order-flow generator.
Simulates self-exciting clustering of market orders, limit arrivals, and cancels.
Generates reproducible synthetic dataset with fixed seed for backtesting and sanity benchmarking.
"""

import gzip
import math
import os
import random
import sys

def generate_hawkes_order_flow(
    total_events: int = 150000,
    seed: int = 42,
    output_file: str = "data/synthetic_market_data.csv"
):
    print(f"[*] Generating synthetic Hawkes order flow: {total_events} events (seed={seed}) -> {output_file}")
    os.makedirs(os.path.dirname(output_file), exist_ok=True)
    random.seed(seed)

    # Hawkes parameters for self-exciting jump clustering
    mu_base = 50.0      # Base arrival rate (events per second)
    alpha = 35.0        # Excitation amplitude
    beta = 10.0         # Decay rate (half-life ~ 0.07s)

    current_time_ns = 1_700_000_000_000_000_000 # 2023-11-14 22:13:20 UTC
    mid_price = 6000000 # 60,000.00 USDT (0.01 tick = 6,000,000 ticks)

    gz_file = output_file + ".gz" if not output_file.endswith(".gz") else output_file
    csv_file = output_file[:-3] if output_file.endswith(".gz") else output_file

    with open(csv_file, "wt", encoding="utf-8") as f_csv, gzip.open(gz_file, "wt", encoding="utf-8") as f_gz:
        def write_line(line):
            f_csv.write(line)
            f_gz.write(line)

        write_line("event_type,timestamp,side,price,qty\n")

        # 1. Initial Snapshot (100 levels on both sides)
        for i in range(1, 101):
            bid_px = mid_price - i * 10
            ask_px = mid_price + i * 10
            qty = random.randint(100, 500)
            write_line(f"S,{current_time_ns},BUY,{bid_px},{qty}\n")
            write_line(f"S,{current_time_ns},SELL,{ask_px},{qty}\n")

        # Hawkes event generation via Ogata's thinning method
        event_count = 0
        intensity = mu_base
        history = [] # list of (time_sec, alpha)

        t_sec = 0.0

        while event_count < total_events:
            # Upper bound on intensity
            # Intensity decay
            lambda_bar = mu_base
            for (t_hist, a_hist) in history[-50:]:
                dt = t_sec - t_hist
                if dt > 0:
                    lambda_bar += a_hist * math.exp(-beta * dt)

            # Sample next candidate time step from homogeneous Poisson(lambda_bar)
            u1 = random.random()
            if u1 <= 0:
                continue
            delta_t = -math.log(u1) / max(lambda_bar, 1.0)
            t_sec += delta_t

            # Compute exact intensity at new time
            lambda_t = mu_base
            for (t_hist, a_hist) in history[-50:]:
                dt = t_sec - t_hist
                if dt > 0:
                    lambda_t += a_hist * math.exp(-beta * dt)

            # Acceptance-rejection
            u2 = random.random()
            if u2 > (lambda_t / lambda_bar):
                continue

            # Event accepted!
            history.append((t_sec, alpha))
            current_time_ns += int(delta_t * 1e9)
            event_count += 1

            # Determine event type
            r = random.random()
            side = "BUY" if random.random() < 0.5 else "SELL"

            if r < 0.40:
                # 40% Depth Delta near touch
                offset = int(abs(random.gauss(1, 5))) * 10 + 10
                px = (mid_price - offset) if side == "BUY" else (mid_price + offset)
                qty = random.randint(50, 400)
                write_line(f"D,{current_time_ns},{side},{px},{qty}\n")

            elif r < 0.70:
                # 30% Cancellations (qty = 0)
                offset = int(abs(random.gauss(2, 6))) * 10 + 10
                px = (mid_price - offset) if side == "BUY" else (mid_price + offset)
                write_line(f"D,{current_time_ns},{side},{px},0\n")

            else:
                # 30% Market Trades (triggers price drift / volatility clustering)
                # Drift mid price
                drift = random.choice([-10, 0, 10])
                mid_price += drift
                trade_px = (mid_price + 10) if side == "BUY" else (mid_price - 10)
                qty = random.randint(20, 150)
                write_line(f"T,{current_time_ns},{side},{trade_px},{qty}\n")

            if event_count % 25000 == 0:
                print(f"  [+] Generated {event_count}/{total_events} Hawkes events...")

    print(f"\n[SUCCESS] Generated {total_events} synthetic Hawkes events in {output_file}.")

if __name__ == "__main__":
    n = 150000
    if len(sys.argv) > 1:
        n = int(sys.argv[1])
    generate_hawkes_order_flow(n)
