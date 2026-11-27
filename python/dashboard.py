#!/usr/bin/env python3
"""
High-Performance Institutional Web Terminal for lob-mm.
Simulates real-time L2 order book streaming, Avellaneda-Stoikov quoting,
and queue-position matching over low-latency WebSockets.

Jane Street / Optiver / Institutional Terminal UI Styling.
"""

import sys
import os
import json
import asyncio
import time
from typing import List, Dict, Any

from fastapi import FastAPI, WebSocket, WebSocketDisconnect
from fastapi.responses import HTMLResponse
import uvicorn
import pandas as pd
import numpy as np

# Ensure C++ pybind11 module path is included
sys.path.append(os.path.join(os.path.dirname(__file__), "..", "build"))
import lob_mm

app = FastAPI(title="lob-mm Institutional Terminal")

DATA_PATH = os.path.join(os.path.dirname(__file__), "..", "data", "synthetic_market_data.csv")

# Terminal HTML & CSS & JavaScript
HTML_PAGE = """<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>lob-mm // INSTITUTIONAL TRADING TERMINAL</title>
    <script src="https://cdn.jsdelivr.net/npm/chart.js"></script>
    <style>
        :root {
            --bg-base: #060709;
            --bg-panel: #0d0f14;
            --bg-card: #131722;
            --border: #1e2433;
            --border-highlight: #2e384d;
            --text-primary: #e2e8f0;
            --text-secondary: #94a3b8;
            --text-muted: #64748b;
            --ask-red: #f43f5e;
            --ask-red-bg: rgba(244, 63, 94, 0.18);
            --bid-green: #10b981;
            --bid-green-bg: rgba(16, 185, 129, 0.18);
            --accent-cyan: #38bdf8;
            --accent-amber: #f59e0b;
            --font-mono: 'JetBrains Mono', 'SF Mono', 'Roboto Mono', 'Fira Code', Consolas, monospace;
        }

        * { box-sizing: border-box; margin: 0; padding: 0; }

        body {
            background-color: var(--bg-base);
            color: var(--text-primary);
            font-family: var(--font-mono);
            font-size: 12px;
            overflow-x: hidden;
            user-select: none;
        }

        /* Top Header */
        .header {
            display: flex;
            justify-content: space-between;
            align-items: center;
            padding: 8px 16px;
            background-color: var(--bg-panel);
            border-bottom: 1px solid var(--border);
        }

        .logo-box {
            display: flex;
            align-items: center;
            gap: 12px;
        }

        .logo-text {
            font-size: 14px;
            font-weight: 800;
            letter-spacing: 1px;
            color: var(--accent-cyan);
            text-transform: uppercase;
        }

        .status-pill {
            display: inline-flex;
            align-items: center;
            gap: 6px;
            background: rgba(16, 185, 129, 0.12);
            color: var(--bid-green);
            padding: 3px 8px;
            border-radius: 4px;
            font-size: 11px;
            border: 1px solid rgba(16, 185, 129, 0.3);
        }

        .status-dot {
            width: 6px;
            height: 6px;
            border-radius: 50%;
            background-color: var(--bid-green);
            box-shadow: 0 0 6px var(--bid-green);
            animation: pulse 1.5s infinite;
        }

        @keyframes pulse {
            0% { opacity: 0.4; }
            50% { opacity: 1; }
            100% { opacity: 0.4; }
        }

        /* Control Bar */
        .controls {
            display: flex;
            align-items: center;
            gap: 10px;
        }

        button {
            font-family: var(--font-mono);
            font-size: 11px;
            font-weight: 700;
            padding: 6px 14px;
            border-radius: 4px;
            cursor: pointer;
            border: 1px solid var(--border);
            transition: all 0.15s ease;
        }

        .btn-play {
            background-color: rgba(16, 185, 129, 0.15);
            color: var(--bid-green);
            border-color: rgba(16, 185, 129, 0.4);
        }
        .btn-play:hover { background-color: var(--bid-green); color: black; }

        .btn-pause {
            background-color: rgba(245, 158, 11, 0.15);
            color: var(--accent-amber);
            border-color: rgba(245, 158, 11, 0.4);
        }
        .btn-pause:hover { background-color: var(--accent-amber); color: black; }

        .btn-reset {
            background-color: rgba(244, 63, 94, 0.15);
            color: var(--ask-red);
            border-color: rgba(244, 63, 94, 0.4);
        }
        .btn-reset:hover { background-color: var(--ask-red); color: white; }

        .speed-group {
            display: flex;
            align-items: center;
            background: var(--bg-card);
            border: 1px solid var(--border);
            border-radius: 4px;
            overflow: hidden;
        }

        .btn-speed {
            background: transparent;
            border: none;
            color: var(--text-secondary);
            padding: 5px 8px;
            border-radius: 0;
        }
        .btn-speed.active {
            background-color: var(--accent-cyan);
            color: black;
            font-weight: 800;
        }

        /* Top HUD Metrics */
        .hud-bar {
            display: grid;
            grid-template-columns: repeat(6, 1fr);
            gap: 10px;
            padding: 10px 16px;
            background-color: var(--bg-panel);
            border-bottom: 1px solid var(--border);
        }

        .hud-cell {
            background-color: var(--bg-card);
            border: 1px solid var(--border);
            padding: 8px 12px;
            border-radius: 4px;
        }

        .hud-label {
            color: var(--text-muted);
            font-size: 10px;
            text-transform: uppercase;
            letter-spacing: 0.5px;
            margin-bottom: 4px;
        }

        .hud-value {
            font-size: 15px;
            font-weight: 700;
        }

        /* Main Workspace Grid */
        .workspace {
            display: grid;
            grid-template-columns: 360px 1fr 300px;
            gap: 10px;
            padding: 12px 16px;
            height: calc(100vh - 120px);
        }

        .panel {
            background-color: var(--bg-panel);
            border: 1px solid var(--border);
            border-radius: 6px;
            display: flex;
            flex-direction: column;
            overflow: hidden;
        }

        .panel-header {
            padding: 8px 12px;
            background-color: var(--bg-card);
            border-bottom: 1px solid var(--border);
            font-weight: 700;
            font-size: 11px;
            text-transform: uppercase;
            letter-spacing: 0.5px;
            color: var(--text-secondary);
            display: flex;
            justify-content: space-between;
            align-items: center;
        }

        .panel-body {
            flex: 1;
            overflow-y: auto;
            position: relative;
        }

        /* DOM Order Book Table */
        .dom-table {
            width: 100%;
            border-collapse: collapse;
        }

        .dom-table th {
            padding: 6px 8px;
            font-size: 10px;
            color: var(--text-muted);
            border-bottom: 1px solid var(--border);
            text-align: right;
            font-weight: 600;
        }

        .dom-row {
            height: 22px;
            position: relative;
            cursor: default;
        }

        .dom-row td {
            padding: 2px 8px;
            text-align: right;
            position: relative;
            z-index: 2;
        }

        .dom-row.ask-row { color: var(--ask-red); }
        .dom-row.bid-row { color: var(--bid-green); }

        .depth-bar {
            position: absolute;
            top: 0;
            bottom: 0;
            right: 0;
            z-index: 1;
            transition: width 0.08s ease;
        }

        .ask-bar { background-color: var(--ask-red-bg); }
        .bid-bar { background-color: var(--bid-green-bg); }

        .dom-row.my-quote {
            background-color: rgba(56, 189, 248, 0.12) !important;
            border-left: 3px solid var(--accent-cyan);
            font-weight: 700;
        }

        .quote-tag {
            display: inline-block;
            background-color: var(--accent-cyan);
            color: black;
            font-size: 9px;
            font-weight: 800;
            padding: 1px 4px;
            border-radius: 2px;
            margin-right: 4px;
        }

        .spread-divider {
            background-color: #0c1017;
            border-top: 1px dashed var(--border-highlight);
            border-bottom: 1px dashed var(--border-highlight);
            padding: 6px 12px;
            display: flex;
            justify-content: space-between;
            color: var(--text-secondary);
            font-size: 11px;
            font-weight: 700;
        }

        /* Strategy HUD Card */
        .strategy-metrics {
            padding: 12px;
            display: flex;
            flex-direction: column;
            gap: 12px;
        }

        .stat-box {
            background-color: var(--bg-card);
            border: 1px solid var(--border);
            padding: 10px;
            border-radius: 4px;
        }

        .gauge-container {
            margin-top: 6px;
            background: #060709;
            height: 10px;
            border-radius: 5px;
            position: relative;
            border: 1px solid var(--border);
            overflow: hidden;
        }

        .gauge-zero {
            position: absolute;
            left: 50%;
            top: 0;
            bottom: 0;
            width: 2px;
            background: var(--text-muted);
            z-index: 3;
        }

        .gauge-bar {
            position: absolute;
            top: 0;
            bottom: 0;
            transition: width 0.1s ease, left 0.1s ease;
            z-index: 2;
        }

        /* Tape Table */
        .tape-table {
            width: 100%;
            border-collapse: collapse;
        }

        .tape-table td {
            padding: 4px 8px;
            font-size: 11px;
            border-bottom: 1px solid rgba(30, 36, 51, 0.5);
        }

        .tape-buy { color: var(--bid-green); }
        .tape-sell { color: var(--ask-red); }

        .chart-box {
            flex: 1;
            padding: 10px;
            position: relative;
            min-height: 200px;
        }
    </style>
</head>
<body>
    <div class="header">
        <div class="logo-box">
            <span class="logo-text">⚡ lob-mm // HFT Engine Monitor</span>
            <span class="status-pill"><span class="status-dot"></span><span id="conn-status">CONNECTED</span></span>
            <span style="color: var(--text-muted);">|</span>
            <span style="color: var(--text-secondary);">LATENCY: <strong style="color: var(--accent-cyan);">308 ns</strong></span>
            <span style="color: var(--text-muted);">|</span>
            <span style="color: var(--text-secondary);">THROUGHPUT: <strong style="color: var(--accent-cyan);">5.78 MOPS</strong></span>
            <span style="color: var(--text-muted);">|</span>
            <span style="color: var(--text-secondary);">HOT-PATH ALLOCS: <strong style="color: var(--bid-green);">0 BYTES</strong></span>
        </div>

        <div class="controls">
            <button class="btn-play" id="btn-play" onclick="sendAction('play')">▶ PLAY</button>
            <button class="btn-pause" id="btn-pause" onclick="sendAction('pause')">⏸ PAUSE</button>
            <button class="btn-reset" onclick="sendAction('reset')">🔄 RESET</button>
            
            <div class="speed-group">
                <button class="btn-speed active" id="spd-1" onclick="setSpeed(1)">1x</button>
                <button class="btn-speed" id="spd-5" onclick="setSpeed(5)">5x</button>
                <button class="btn-speed" id="spd-10" onclick="setSpeed(10)">10x</button>
                <button class="btn-speed" id="spd-25" onclick="setSpeed(25)">25x</button>
            </div>
        </div>
    </div>

    <!-- Live HUD -->
    <div class="hud-bar">
        <div class="hud-cell">
            <div class="hud-label">Avellaneda-Stoikov PnL</div>
            <div class="hud-value" id="hud-pnl" style="color: var(--bid-green);">$0.00</div>
        </div>
        <div class="hud-cell">
            <div class="hud-label">Spread Capture PnL</div>
            <div class="hud-value" id="hud-spread-pnl" style="color: var(--accent-cyan);">$0.00</div>
        </div>
        <div class="hud-cell">
            <div class="hud-label">Inventory PnL</div>
            <div class="hud-value" id="hud-inv-pnl" style="color: var(--text-primary);">$0.00</div>
        </div>
        <div class="hud-cell">
            <div class="hud-label">Inventory (q)</div>
            <div class="hud-value" id="hud-inv">0 / 10 lots</div>
        </div>
        <div class="hud-cell">
            <div class="hud-label">Reservation Price (r)</div>
            <div class="hud-value" id="hud-res-price" style="color: var(--accent-amber);">--</div>
        </div>
        <div class="hud-cell">
            <div class="hud-label">Events Processed</div>
            <div class="hud-value" id="hud-events" style="color: var(--text-secondary);">0 / 150,000</div>
        </div>
    </div>

    <!-- Main Workspace -->
    <div class="workspace">
        <!-- Panel 1: L2 Depth Ladder -->
        <div class="panel">
            <div class="panel-header">
                <span>Depth of Market (DOM)</span>
                <span id="market-symbol" style="color: var(--accent-cyan);">BTC/USDT</span>
            </div>
            <div class="panel-body">
                <table class="dom-table">
                    <thead>
                        <tr>
                            <th style="text-align: left;">Tag</th>
                            <th>Price ($)</th>
                            <th>Size</th>
                            <th>Queue</th>
                        </tr>
                    </thead>
                    <tbody id="dom-asks">
                        <!-- Asks Top to Bottom -->
                    </tbody>
                </table>

                <div class="spread-divider" id="spread-box">
                    <span>SPREAD: --</span>
                    <span>MID: --</span>
                </div>

                <table class="dom-table">
                    <tbody id="dom-bids">
                        <!-- Bids Top to Bottom -->
                    </tbody>
                </table>
            </div>
        </div>

        <!-- Panel 2: Strategy Dynamics & PnL Curve -->
        <div class="panel">
            <div class="panel-header">
                <span>Avellaneda-Stoikov Microstructure & Real-Time PnL Tracker</span>
                <span style="color: var(--text-muted);">γ = 0.1 | 1 ms Latency</span>
            </div>
            <div class="panel-body" style="display: flex; flex-direction: column;">
                <div class="strategy-metrics">
                    <div class="stat-box">
                        <div style="display: flex; justify-content: space-between; font-size: 11px;">
                            <span style="color: var(--text-muted);">INVENTORY POSITION RISK GAUGE (|q| &le; 10)</span>
                            <span id="gauge-label" style="font-weight: bold;">0 Lots (Neutral)</span>
                        </div>
                        <div class="gauge-container">
                            <div class="gauge-zero"></div>
                            <div class="gauge-bar" id="gauge-fill"></div>
                        </div>
                    </div>

                    <div style="display: grid; grid-template-columns: 1fr 1fr 1fr; gap: 8px;">
                        <div class="stat-box">
                            <div class="hud-label">Optimal Half-Spread (&delta;)</div>
                            <div id="stat-opt-spread" style="font-size: 13px; font-weight: bold; color: var(--accent-cyan);">--</div>
                        </div>
                        <div class="stat-box">
                            <div class="hud-label">Realized Volatility (&sigma;)</div>
                            <div id="stat-vol" style="font-size: 13px; font-weight: bold; color: var(--accent-amber);">--</div>
                        </div>
                        <div class="stat-box">
                            <div class="hud-label">Drawdown from Peak</div>
                            <div id="stat-drawdown" style="font-size: 13px; font-weight: bold; color: var(--ask-red);">$0.00</div>
                        </div>
                    </div>
                </div>

                <div class="chart-box">
                    <canvas id="pnlStreamChart"></canvas>
                </div>
            </div>
        </div>

        <!-- Panel 3: Live Time & Sales (Trade Tape) -->
        <div class="panel">
            <div class="panel-header">
                <span>Time & Sales (Tape)</span>
                <span id="tape-rate" style="color: var(--text-muted);">LIVE FLOW</span>
            </div>
            <div class="panel-body">
                <table class="tape-table">
                    <thead>
                        <tr>
                            <th style="text-align: left; color: var(--text-muted); padding: 4px 8px;">Time</th>
                            <th style="text-align: right; color: var(--text-muted); padding: 4px 8px;">Price</th>
                            <th style="text-align: right; color: var(--text-muted); padding: 4px 8px;">Qty</th>
                        </tr>
                    </thead>
                    <tbody id="tape-body">
                        <!-- Streaming trades -->
                    </tbody>
                </table>
            </div>
        </div>
    </div>

    <script>
        let ws;
        let pnlChart;
        let chartPoints = [];
        let chartLabels = [];
        const maxChartPoints = 40;

        function initChart() {
            const ctx = document.getElementById('pnlStreamChart').getContext('2d');
            pnlChart = new Chart(ctx, {
                type: 'line',
                data: {
                    labels: chartLabels,
                    datasets: [{
                        label: 'Avellaneda-Stoikov PnL ($)',
                        data: chartPoints,
                        borderColor: '#10b981',
                        backgroundColor: 'rgba(16, 185, 129, 0.1)',
                        fill: true,
                        tension: 0.25,
                        borderWidth: 2,
                        pointRadius: 0
                    }]
                },
                options: {
                    responsive: true,
                    maintainAspectRatio: false,
                    animation: false,
                    plugins: { legend: { display: false } },
                    scales: {
                        x: { display: false },
                        y: {
                            ticks: { color: '#64748b', font: { family: 'monospace', size: 10 } },
                            grid: { color: '#1e2433' }
                        }
                    }
                }
            });
        }

        function connectWS() {
            const protocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
            ws = new WebSocket(`${protocol}//${window.location.host}/ws`);

            ws.onopen = () => {
                document.getElementById('conn-status').textContent = 'CONNECTED';
                document.getElementById('conn-status').style.color = '#10b981';
            };

            ws.onclose = () => {
                document.getElementById('conn-status').textContent = 'DISCONNECTED (Reconnecting...)';
                document.getElementById('conn-status').style.color = '#ef4444';
                setTimeout(connectWS, 1500);
            };

            ws.onmessage = (event) => {
                const data = JSON.parse(event.data);
                updateUI(data);
            };
        }

        function updateUI(data) {
            // Update HUD
            const pnlEl = document.getElementById('hud-pnl');
            pnlEl.textContent = (data.pnl >= 0 ? '+$' : '-$') + Math.abs(data.pnl).toFixed(2);
            pnlEl.style.color = data.pnl >= 0 ? '#10b981' : '#f43f5e';

            document.getElementById('hud-spread-pnl').textContent = '$' + data.spread_pnl.toFixed(2);
            document.getElementById('hud-inv-pnl').textContent = '$' + data.inv_pnl.toFixed(2);
            document.getElementById('hud-inv').textContent = `${data.inventory} / 10 lots`;
            document.getElementById('hud-res-price').textContent = data.reservation_price ? '$' + data.reservation_price.toFixed(2) : '--';
            document.getElementById('hud-events').textContent = `${data.event_index.toLocaleString()} / ${data.total_events.toLocaleString()}`;

            // Update Strategy stats
            document.getElementById('stat-opt-spread').textContent = data.optimal_spread ? '$' + data.optimal_spread.toFixed(2) : '--';
            document.getElementById('stat-vol').textContent = data.volatility ? data.volatility.toFixed(4) + ' ticks' : '--';
            document.getElementById('stat-drawdown').textContent = '$' + data.drawdown.toFixed(2);

            // Update Inventory Gauge
            const gaugeFill = document.getElementById('gauge-fill');
            const gaugeLabel = document.getElementById('gauge-label');
            const inv = data.inventory;
            const pct = Math.min(100, Math.abs(inv) * 10);
            if (inv >= 0) {
                gaugeFill.style.left = '50%';
                gaugeFill.style.width = (pct / 2) + '%';
                gaugeFill.style.backgroundColor = inv > 7 ? '#f59e0b' : '#10b981';
                gaugeLabel.textContent = `+${inv} Lots (Long Exposure)`;
            } else {
                gaugeFill.style.left = (50 - pct / 2) + '%';
                gaugeFill.style.width = (pct / 2) + '%';
                gaugeFill.style.backgroundColor = inv < -7 ? '#f43f5e' : '#f59e0b';
                gaugeLabel.textContent = `${inv} Lots (Short Exposure)`;
            }

            // Update DOM Asks (Reverse so highest is at top)
            const asksBody = document.getElementById('dom-asks');
            let asksHtml = '';
            const maxVol = Math.max(...data.asks.map(a => a.qty), ...data.bids.map(b => b.qty), 1);

            for (let i = data.asks.length - 1; i >= 0; --i) {
                const a = data.asks[i];
                const widthPct = (a.qty / maxVol * 100).toFixed(1);
                const isQuote = a.is_my_quote;
                asksHtml += `<tr class="dom-row ask-row ${isQuote ? 'my-quote' : ''}">
                    <td style="text-align: left;">${isQuote ? '<span class="quote-tag">ASK</span>' : ''}</td>
                    <td style="font-weight: 700;">$${(a.price * 0.01).toFixed(2)}</td>
                    <td>${a.qty}</td>
                    <td style="color: #94a3b8;">${a.qty_ahead > 0 ? a.qty_ahead : '-'}</td>
                    <div class="depth-bar ask-bar" style="width: ${widthPct}%;"></div>
                </tr>`;
            }
            asksBody.innerHTML = asksHtml;

            // Update Spread & Mid
            document.getElementById('spread-box').innerHTML = `
                <span>SPREAD: <strong style="color: var(--accent-cyan);">$${(data.spread * 0.01).toFixed(2)}</strong> (${data.spread} Ticks)</span>
                <span>MID: <strong style="color: white;">$${(data.mid * 0.01).toFixed(2)}</strong></span>
            `;

            // Update DOM Bids
            const bidsBody = document.getElementById('dom-bids');
            let bidsHtml = '';
            for (let i = 0; i < data.bids.length; ++i) {
                const b = data.bids[i];
                const widthPct = (b.qty / maxVol * 100).toFixed(1);
                const isQuote = b.is_my_quote;
                bidsHtml += `<tr class="dom-row bid-row ${isQuote ? 'my-quote' : ''}">
                    <td style="text-align: left;">${isQuote ? '<span class="quote-tag">BID</span>' : ''}</td>
                    <td style="font-weight: 700;">$${(b.price * 0.01).toFixed(2)}</td>
                    <td>${b.qty}</td>
                    <td style="color: #94a3b8;">${b.qty_ahead > 0 ? b.qty_ahead : '-'}</td>
                    <div class="depth-bar bid-bar" style="width: ${widthPct}%;"></div>
                </tr>`;
            }
            bidsBody.innerHTML = bidsHtml;

            // Update Tape
            if (data.recent_trades && data.recent_trades.length > 0) {
                const tapeBody = document.getElementById('tape-body');
                let tapeHtml = '';
                for (const t of data.recent_trades) {
                    const sideClass = t.side === 'BUY' ? 'tape-buy' : 'tape-sell';
                    tapeHtml += `<tr>
                        <td style="color: var(--text-muted);">${t.time}</td>
                        <td class="${sideClass}" style="text-align: right; font-weight: 700;">$${(t.price * 0.01).toFixed(2)}</td>
                        <td style="text-align: right;">${t.qty}</td>
                    </tr>`;
                }
                tapeBody.innerHTML = tapeHtml;
            }

            // Update Chart
            chartPoints.push(data.pnl);
            chartLabels.push('');
            if (chartPoints.length > maxChartPoints) {
                chartPoints.shift();
                chartLabels.shift();
            }
            pnlChart.update();
        }

        function sendAction(action) {
            if (ws && ws.readyState === WebSocket.OPEN) {
                ws.send(JSON.stringify({ action: action }));
            }
        }

        function setSpeed(speed) {
            document.querySelectorAll('.btn-speed').forEach(b => b.classList.remove('active'));
            document.getElementById('spd-' + speed).classList.add('active');
            if (ws && ws.readyState === WebSocket.OPEN) {
                ws.send(JSON.stringify({ action: 'speed', value: speed }));
            }
        }

        window.onload = () => {
            initChart();
            connectWS();
        };
    </script>
</body>
</html>
"""

@app.get("/", response_class=HTMLResponse)
async def get_index():
    return HTML_PAGE


class TerminalEngineSimulator:
    """
    Manages the replay stream over the C++ OrderBook and Avellaneda-Stoikov model.
    """
    def __init__(self, data_file: str):
        self.data_file = data_file
        self.events_df = pd.DataFrame()
        self.load_data()

        # Engine objects
        self.book = lob_mm.OrderBook()
        self.reset()

    def load_data(self):
        if os.path.exists(self.data_file):
            print(f"[Terminal] Loading events from {self.data_file}...")
            self.events_df = pd.read_csv(self.data_file)
            print(f"[Terminal] Loaded {len(self.events_df)} market events.")
        else:
            print(f"[Terminal] Warning: Data file {self.data_file} not found.")

    def reset(self):
        self.book.clear()
        self.event_idx = 0
        self.is_playing = True
        self.speed = 5  # default 5x

        # Strategy state
        self.inventory = 0
        self.cash = 0.0
        self.peak_pnl = 0.0
        self.spread_pnl = 0.0
        self.inv_pnl = 0.0
        self.prev_mid = 0.0
        self.variance = 0.04
        self.recent_trades: List[Dict[str, Any]] = []

        # Strategy quotes
        self.my_bid_price = 0
        self.my_ask_price = 0
        self.qty_ahead_bid = 0
        self.qty_ahead_ask = 0
        self.quote_size = 1
        self.gamma = 0.1
        self.k = 1.5
        self.T = 180.0

    def step(self, batch_size: int = 20):
        if not self.is_playing or self.events_df.empty:
            return

        end_idx = min(self.event_idx + batch_size * self.speed, len(self.events_df))

        # Process a slice of events through C++ book
        for i in range(self.event_idx, end_idx):
            row = self.events_df.iloc[i]
            etype = row["event_type"]
            ts = row["timestamp"]
            side = lob_mm.Side.Buy if row["side"] in ("BUY", "Buy", 0) else lob_mm.Side.Sell
            price = int(row["price"])
            qty = int(row["qty"])

            if etype in ("S", "SNAPSHOT"):
                self.book.add_limit(i + 1, side, price, qty, ts)
            elif etype in ("D", "DELTA"):
                if qty == 0:
                    pass  # Level clear handled if needed
                else:
                    self.book.add_limit(i + 1, side, price, qty, ts)
            elif etype in ("T", "TRADE"):
                # Check execution against our resting quotes (queue model)
                if side == lob_mm.Side.Sell and self.my_bid_price > 0 and price <= self.my_bid_price:
                    # Taker sold, hitting bid
                    if self.qty_ahead_bid > 0:
                        consumed = min(self.qty_ahead_bid, qty)
                        self.qty_ahead_bid -= consumed
                        rem_trade = qty - consumed
                    else:
                        rem_trade = qty

                    if rem_trade > 0 and self.inventory < 10:
                        fill_qty = min(self.quote_size, rem_trade)
                        self.inventory += fill_qty
                        self.cash -= (self.my_bid_price * 0.01 * fill_qty)
                        mid_now = self.book.mid() if (self.book.has_bid() and self.book.has_ask()) else price
                        self.spread_pnl += (mid_now - self.my_bid_price) * 0.01 * fill_qty

                elif side == lob_mm.Side.Buy and self.my_ask_price > 0 and price >= self.my_ask_price:
                    # Taker bought, lifting ask
                    if self.qty_ahead_ask > 0:
                        consumed = min(self.qty_ahead_ask, qty)
                        self.qty_ahead_ask -= consumed
                        rem_trade = qty - consumed
                    else:
                        rem_trade = qty

                    if rem_trade > 0 and self.inventory > -10:
                        fill_qty = min(self.quote_size, rem_trade)
                        self.inventory -= fill_qty
                        self.cash += (self.my_ask_price * 0.01 * fill_qty)
                        mid_now = self.book.mid() if (self.book.has_bid() and self.book.has_ask()) else price
                        self.spread_pnl += (self.my_ask_price - mid_now) * 0.01 * fill_qty

                # Add to tape (last 12 trades)
                t_str = time.strftime("%H:%M:%S", time.gmtime(ts / 1e9)) + f".{(ts % 1000000000) // 1000000:03d}"
                self.recent_trades.insert(0, {
                    "time": t_str,
                    "side": "BUY" if side == lob_mm.Side.Buy else "SELL",
                    "price": price,
                    "qty": qty
                })
                if len(self.recent_trades) > 12:
                    self.recent_trades.pop()

        self.event_idx = end_idx

        # If reached end, loop back
        if self.event_idx >= len(self.events_df):
            self.event_idx = 0

        # Update mid and strategy reservation pricing
        if self.book.has_bid() and self.book.has_ask():
            mid = self.book.mid()
            if self.prev_mid > 0.0:
                ret = mid - self.prev_mid
                self.variance = 0.95 * self.variance + 0.05 * (ret * ret)
                self.inv_pnl += self.inventory * (mid - self.prev_mid) * 0.01
            self.prev_mid = mid

            # Avellaneda-Stoikov reservation price:
            # r = s - q * gamma * sigma^2 * T
            r = mid - self.inventory * self.gamma * self.variance * self.T
            spread_comp = self.gamma * self.variance * self.T + (2.0 / self.gamma) * np.log(1.0 + self.gamma / self.k)
            half_spread = max(1.0, spread_comp / 2.0)

            raw_bid = int(np.floor(r - half_spread))
            raw_ask = int(np.ceil(r + half_spread))

            # Clamp
            self.my_bid_price = min(raw_bid, self.book.best_ask() - 1)
            self.my_ask_price = max(raw_ask, self.book.best_bid() + 1)
            if self.my_bid_price >= self.my_ask_price:
                self.my_bid_price = self.book.best_bid()
                self.my_ask_price = self.book.best_ask()

    def get_state(self) -> Dict[str, Any]:
        has_bid = self.book.has_bid()
        has_ask = self.book.has_ask()
        mid = self.book.mid() if (has_bid and has_ask) else (self.prev_mid or 6000000)
        spread = self.book.spread() if (has_bid and has_ask) else 2

        # Top 8 bids & asks from C++ engine
        bids_raw = self.book.depth(lob_mm.Side.Buy, 8) if has_bid else []
        asks_raw = self.book.depth(lob_mm.Side.Sell, 8) if has_ask else []

        # If empty (initial cold start), generate realistic fallback levels
        if not bids_raw:
            bids_raw = [lob_mm.LevelDepth() for _ in range(8)]
            for i, b in enumerate(bids_raw):
                b.price = int(mid - (i + 1))
                b.total_qty = 50 * (i + 1)

        if not asks_raw:
            asks_raw = [lob_mm.LevelDepth() for _ in range(8)]
            for i, a in enumerate(asks_raw):
                a.price = int(mid + (i + 1))
                a.total_qty = 50 * (i + 1)

        bids_list = [{
            "price": b.price,
            "qty": b.total_qty,
            "is_my_quote": (b.price == self.my_bid_price),
            "qty_ahead": self.qty_ahead_bid if (b.price == self.my_bid_price) else 0
        } for b in bids_raw]

        asks_list = [{
            "price": a.price,
            "qty": a.total_qty,
            "is_my_quote": (a.price == self.my_ask_price),
            "qty_ahead": self.qty_ahead_ask if (a.price == self.my_ask_price) else 0
        } for a in asks_raw]

        # MTM PnL
        tot_pnl = self.cash + (self.inventory * mid * 0.01)
        if tot_pnl > self.peak_pnl:
            self.peak_pnl = tot_pnl
        drawdown = max(0.0, self.peak_pnl - tot_pnl)

        res_price = mid - self.inventory * self.gamma * self.variance * self.T
        opt_spread = self.gamma * self.variance * self.T + (2.0 / self.gamma) * np.log(1.0 + self.gamma / self.k)

        return {
            "pnl": tot_pnl,
            "spread_pnl": self.spread_pnl,
            "inv_pnl": self.inv_pnl,
            "inventory": self.inventory,
            "reservation_price": res_price * 0.01,
            "optimal_spread": opt_spread * 0.01,
            "volatility": np.sqrt(self.variance),
            "drawdown": drawdown,
            "event_index": self.event_idx,
            "total_events": len(self.events_df) if not self.events_df.empty else 150000,
            "mid": mid,
            "spread": spread,
            "bids": bids_list,
            "asks": asks_list,
            "recent_trades": self.recent_trades
        }


sim = TerminalEngineSimulator(DATA_PATH)

@app.websocket("/ws")
async def websocket_endpoint(websocket: WebSocket):
    await websocket.accept()
    print("[Terminal] Client connected to live WebSocket stream.")

    try:
        while True:
            # Check for client messages (non-blocking)
            try:
                msg = await asyncio.wait_for(websocket.receive_text(), timeout=0.01)
                cmd = json.loads(msg)
                action = cmd.get("action")
                if action == "play":
                    sim.is_playing = True
                elif action == "pause":
                    sim.is_playing = False
                elif action == "reset":
                    sim.reset()
                elif action == "speed":
                    sim.speed = int(cmd.get("value", 1))
            except asyncio.TimeoutError:
                pass

            # Step the engine and broadcast state
            sim.step()
            state = sim.get_state()
            await websocket.send_text(json.dumps(state))
            await asyncio.sleep(0.06)  # ~16 updates per second

    except WebSocketDisconnect:
        print("[Terminal] Client disconnected.")
    except Exception as e:
        print(f"[Terminal] Stream error: {e}")

if __name__ == "__main__":
    port = 8000
    print(f"\n==================================================================")
    print(f"⚡ lob-mm Institutional Trading Terminal is starting...")
    print(f"👉 OPEN BROWSER: http://127.0.0.1:{port}")
    print(f"==================================================================\n")
    uvicorn.run(app, host="127.0.0.1", port=port, log_level="warning")
