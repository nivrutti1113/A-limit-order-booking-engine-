#!/usr/bin/env python3
"""
reference_book.py: Obviously-correct, simple reference Limit Order Book.
Uses simple sorted lists and FIFO deques for differential fuzz testing.
"""

from collections import deque
from typing import Dict, List, Tuple, Optional

class ReferenceOrderBook:
    def __init__(self):
        # Bids: price -> deque of [order_id, qty] (sorted descending by price)
        self.bids: Dict[int, deque] = {}
        # Asks: price -> deque of [order_id, qty] (sorted ascending by price)
        self.asks: Dict[int, deque] = {}
        # order_id -> (price, side)
        self.orders: Dict[int, Tuple[int, str]] = {}

    def add_limit(self, order_id: int, side: str, price: int, qty: int, ts: int) -> List[dict]:
        fills = []
        if order_id <= 0 or qty <= 0 or price <= 0 or order_id in self.orders:
            return fills

        side = side.upper()
        rem_qty = qty

        if side == "BUY":
            # Match against lowest asks <= price
            while rem_qty > 0 and self.asks:
                best_ask = min(self.asks.keys())
                if best_ask > price:
                    break
                queue = self.asks[best_ask]
                while queue and rem_qty > 0:
                    maker = queue[0]
                    fill_qty = min(rem_qty, maker[1])
                    fills.append({
                        "maker_order_id": maker[0],
                        "taker_order_id": order_id,
                        "price": best_ask,
                        "qty": fill_qty,
                        "timestamp": ts,
                        "taker_side": "BUY"
                    })
                    rem_qty -= fill_qty
                    maker[1] -= fill_qty
                    if maker[1] == 0:
                        del self.orders[maker[0]]
                        queue.popleft()
                if not queue:
                    del self.asks[best_ask]

            if rem_qty > 0:
                if price not in self.bids:
                    self.bids[price] = deque()
                self.bids[price].append([order_id, rem_qty])
                self.orders[order_id] = (price, "BUY")

        elif side == "SELL":
            # Match against highest bids >= price
            while rem_qty > 0 and self.bids:
                best_bid = max(self.bids.keys())
                if best_bid < price:
                    break
                queue = self.bids[best_bid]
                while queue and rem_qty > 0:
                    maker = queue[0]
                    fill_qty = min(rem_qty, maker[1])
                    fills.append({
                        "maker_order_id": maker[0],
                        "taker_order_id": order_id,
                        "price": best_bid,
                        "qty": fill_qty,
                        "timestamp": ts,
                        "taker_side": "SELL"
                    })
                    rem_qty -= fill_qty
                    maker[1] -= fill_qty
                    if maker[1] == 0:
                        del self.orders[maker[0]]
                        queue.popleft()
                if not queue:
                    del self.bids[best_bid]

            if rem_qty > 0:
                if price not in self.asks:
                    self.asks[price] = deque()
                self.asks[price].append([order_id, rem_qty])
                self.orders[order_id] = (price, "SELL")

        return fills

    def add_market(self, order_id: int, side: str, qty: int, ts: int) -> List[dict]:
        fills = []
        if order_id <= 0 or qty <= 0 or order_id in self.orders:
            return fills

        side = side.upper()
        rem_qty = qty

        if side == "BUY":
            while rem_qty > 0 and self.asks:
                best_ask = min(self.asks.keys())
                queue = self.asks[best_ask]
                while queue and rem_qty > 0:
                    maker = queue[0]
                    fill_qty = min(rem_qty, maker[1])
                    fills.append({
                        "maker_order_id": maker[0],
                        "taker_order_id": order_id,
                        "price": best_ask,
                        "qty": fill_qty,
                        "timestamp": ts,
                        "taker_side": "BUY"
                    })
                    rem_qty -= fill_qty
                    maker[1] -= fill_qty
                    if maker[1] == 0:
                        del self.orders[maker[0]]
                        queue.popleft()
                if not queue:
                    del self.asks[best_ask]
        elif side == "SELL":
            while rem_qty > 0 and self.bids:
                best_bid = max(self.bids.keys())
                queue = self.bids[best_bid]
                while queue and rem_qty > 0:
                    maker = queue[0]
                    fill_qty = min(rem_qty, maker[1])
                    fills.append({
                        "maker_order_id": maker[0],
                        "taker_order_id": order_id,
                        "price": best_bid,
                        "qty": fill_qty,
                        "timestamp": ts,
                        "taker_side": "SELL"
                    })
                    rem_qty -= fill_qty
                    maker[1] -= fill_qty
                    if maker[1] == 0:
                        del self.orders[maker[0]]
                        queue.popleft()
                if not queue:
                    del self.bids[best_bid]

        return fills

    def cancel(self, order_id: int) -> bool:
        if order_id not in self.orders:
            return False
        price, side = self.orders[order_id]
        levels = self.bids if side == "BUY" else self.asks
        if price in levels:
            queue = levels[price]
            levels[price] = deque(o for o in queue if o[0] != order_id)
            if not levels[price]:
                del levels[price]
        del self.orders[order_id]
        return True

    def modify(self, order_id: int, new_qty: int, ts: int = 0) -> bool:
        if new_qty <= 0:
            return self.cancel(order_id)
        if order_id not in self.orders:
            return False

        price, side = self.orders[order_id]
        levels = self.bids if side == "BUY" else self.asks
        queue = levels[price]

        # Find current order
        curr_order = None
        for o in queue:
            if o[0] == order_id:
                curr_order = o
                break

        if not curr_order:
            return False

        if new_qty < curr_order[1]:
            # Reduce keeps priority
            curr_order[1] = new_qty
            return True
        elif new_qty > curr_order[1]:
            # Increase loses priority: cancel + append to back
            self.cancel(order_id)
            self.add_limit(order_id, side, price, new_qty, ts)
            return True
        return True

    def depth(self, side: str, n: int) -> List[Tuple[int, int]]:
        side = side.upper()
        res = []
        if side == "BUY":
            sorted_prices = sorted(self.bids.keys(), reverse=True)
            for p in sorted_prices[:n]:
                tot = sum(o[1] for o in self.bids[p])
                res.append((p, tot))
        else:
            sorted_prices = sorted(self.asks.keys())
            for p in sorted_prices[:n]:
                tot = sum(o[1] for o in self.asks[p])
                res.append((p, tot))
        return res

    def best_bid(self) -> Optional[int]:
        return max(self.bids.keys()) if self.bids else None

    def best_ask(self) -> Optional[int]:
        return min(self.asks.keys()) if self.asks else None
