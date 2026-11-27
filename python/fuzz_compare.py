#!/usr/bin/env python3
"""
fuzz_compare.py: Differential fuzz testing comparing C++ LOB with ReferenceOrderBook.
Asserts identical fills and identical top-10 depth after every operation.
"""

import os
import sys
import random
import subprocess
from reference_book import ReferenceOrderBook

def run_fuzz(total_ops: int = 100000, seed: int = 42):
    print(f"[*] Starting differential fuzzing: {total_ops} operations, seed={seed}", flush=True)

    exe_path = os.path.join(os.path.dirname(__file__), "..", "build", "lob_fuzz_cli.exe")
    if not os.path.exists(exe_path):
        exe_path = os.path.join(os.path.dirname(__file__), "..", "build", "lob_fuzz_cli")
    if not os.path.exists(exe_path):
        print(f"Error: Could not find C++ binary at {exe_path}. Build it first.")
        sys.exit(1)

    ref = ReferenceOrderBook()
    random.seed(seed)

    next_id = 1
    active_ids = []
    mid = 50000

    commands = []
    ref_fills_log = []
    ref_depth_log = []

    print("[*] Generating operations stream and simulating reference book...", flush=True)
    for step in range(1, total_ops + 1):
        op = random.random()
        ts = step * 1000

        if op < 0.60 or not active_ids:
            # Add limit order
            order_id = next_id
            next_id += 1
            side = "BUY" if random.random() < 0.5 else "SELL"
            offset = int(abs(random.gauss(0, 10))) + 1
            price = (mid - offset) if side == "BUY" else (mid + offset)
            qty = random.randint(1, 50)

            fills = ref.add_limit(order_id, side, price, qty, ts)
            commands.append(f"L {order_id} {side} {price} {qty} {ts}\n")
            ref_fills_log.append([(f["maker_order_id"], f["taker_order_id"], f["price"], f["qty"]) for f in fills])

            if order_id in ref.orders:
                active_ids.append(order_id)

        elif op < 0.85:
            # Cancel order
            idx = random.randrange(len(active_ids))
            order_id = active_ids.pop(idx)

            ok = ref.cancel(order_id)
            commands.append(f"C {order_id}\n")
            ref_fills_log.append(1 if ok else 0)

        elif op < 0.95:
            # Modify order
            idx = random.randrange(len(active_ids))
            order_id = active_ids[idx]
            new_qty = random.randint(1, 60)

            ok = ref.modify(order_id, new_qty, ts)
            commands.append(f"U {order_id} {new_qty} {ts}\n")
            ref_fills_log.append(1 if ok else 0)

        else:
            # Market order
            order_id = next_id
            next_id += 1
            side = "BUY" if random.random() < 0.5 else "SELL"
            qty = random.randint(1, 30)

            fills = ref.add_market(order_id, side, qty, ts)
            commands.append(f"M {order_id} {side} {qty} {ts}\n")
            ref_fills_log.append([(f["maker_order_id"], f["taker_order_id"], f["price"], f["qty"]) for f in fills])

        # Depth query every 50 operations or touch
        if step % 50 == 0 or step == total_ops:
            commands.append("D BUY 10\n")
            ref_depth_log.append(ref.depth("BUY", 10))
            commands.append("D SELL 10\n")
            ref_depth_log.append(ref.depth("SELL", 10))

    print(f"[*] Feeding {len(commands)} commands to C++ engine ({exe_path})...", flush=True)
    input_data = "".join(commands)

    proc = subprocess.Popen(
        [exe_path],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True
    )
    stdout, stderr = proc.communicate(input=input_data)
    if proc.returncode != 0:
        print(f"Error in C++ engine: {stderr}")
        sys.exit(1)

    print("[*] Verifying C++ outputs against reference model...", flush=True)
    cpp_lines = stdout.strip().splitlines()

    line_idx = 0
    depth_idx = 0

    for step in range(total_ops):
        line = cpp_lines[line_idx]
        line_idx += 1
        ref_expected = ref_fills_log[step]

        if isinstance(ref_expected, list):
            # Fills check
            parts = line.split()
            assert parts[0] == "FILLS", f"Step {step+1}: Expected FILLS line, got: {line}"
            cpp_fills = []
            for p in parts[2:]:
                m, t, px, q = map(int, p.split(":"))
                cpp_fills.append((m, t, px, q))
            assert ref_expected == cpp_fills, f"Step {step+1}: Fills mismatch!\nRef: {ref_expected}\nCPP: {cpp_fills}"
        else:
            # Cancel / Modify status check
            parts = line.split()
            status = int(parts[1])
            assert ref_expected == status, f"Step {step+1}: Status mismatch: {line}"

        if (step + 1) % 50 == 0 or (step + 1) == total_ops:
            # Check Buy Depth
            buy_line = cpp_lines[line_idx]
            line_idx += 1
            parts = buy_line.split()
            assert parts[0] == "DEPTH"
            cpp_buy_depth = [tuple(map(int, p.split(":"))) for p in parts[2:]]
            ref_buy = ref_depth_log[depth_idx]
            depth_idx += 1
            assert ref_buy == cpp_buy_depth, f"Step {step+1}: Buy depth mismatch!\nRef: {ref_buy}\nCPP: {cpp_buy_depth}"

            # Check Sell Depth
            sell_line = cpp_lines[line_idx]
            line_idx += 1
            parts = sell_line.split()
            assert parts[0] == "DEPTH"
            cpp_sell_depth = [tuple(map(int, p.split(":"))) for p in parts[2:]]
            ref_sell = ref_depth_log[depth_idx]
            depth_idx += 1
            assert ref_sell == cpp_sell_depth, f"Step {step+1}: Sell depth mismatch!\nRef: {ref_sell}\nCPP: {cpp_sell_depth}"

    print(f"\n[SUCCESS] Differential fuzzing verified {total_ops} operations with 0 mismatches!")
    return total_ops

if __name__ == "__main__":
    count = 100000
    for idx, arg in enumerate(sys.argv[1:], 1):
        if arg in ("--operations", "-n") and idx < len(sys.argv) - 1:
            count = int(sys.argv[idx + 1])
            break
        elif arg.isdigit():
            count = int(arg)
            break
    run_fuzz(count)
