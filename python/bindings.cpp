#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include "lob/types.hpp"
#include "lob/order_book.hpp"
#include "lob/event.hpp"
#include "lob/simulator.hpp"
#include "lob/avellaneda_stoikov.hpp"

namespace py = pybind11;
using namespace lob;

PYBIND11_MODULE(lob_mm, m) {
    m.doc() = "lob-mm: Ultra-fast C++ Limit Order Book matching engine & market-making simulator";

    // Enums
    py::enum_<Side>(m, "Side")
        .value("Buy", Side::Buy)
        .value("Sell", Side::Sell)
        .export_values();

    py::enum_<CancelAttribution>(m, "CancelAttribution")
        .value("Pessimistic", CancelAttribution::Pessimistic)
        .value("Proportional", CancelAttribution::Proportional)
        .export_values();

    // Structs
    py::class_<LevelDepth>(m, "LevelDepth")
        .def_readwrite("price", &LevelDepth::price)
        .def_readwrite("total_qty", &LevelDepth::total_qty)
        .def_readwrite("order_count", &LevelDepth::order_count)
        .def("__repr__", [](const LevelDepth& d) {
            return "<LevelDepth price=" + std::to_string(d.price) + " qty=" + std::to_string(d.total_qty) + ">";
        });

    py::class_<Fill>(m, "Fill")
        .def_readwrite("maker_order_id", &Fill::maker_order_id)
        .def_readwrite("taker_order_id", &Fill::taker_order_id)
        .def_readwrite("price", &Fill::price)
        .def_readwrite("qty", &Fill::qty)
        .def_readwrite("timestamp", &Fill::timestamp)
        .def_readwrite("taker_side", &Fill::taker_side)
        .def("__repr__", [](const Fill& f) {
            return "<Fill price=" + std::to_string(f.price) + " qty=" + std::to_string(f.qty) + ">";
        });

    py::class_<OrderInfo>(m, "OrderInfo")
        .def_readonly("id", &OrderInfo::id)
        .def_readonly("price", &OrderInfo::price)
        .def_readonly("qty", &OrderInfo::qty)
        .def_readonly("timestamp", &OrderInfo::timestamp)
        .def_readonly("side", &OrderInfo::side);

    // OrderBook (OrderBookFlat)
    py::class_<OrderBook>(m, "OrderBook")
        .def(py::init<>())
        .def("add_limit", [](OrderBook& book, OrderId id, Side side, Price price, Qty qty, Timestamp ts) {
            return book.add_limit(id, side, price, qty, ts);
        }, py::arg("id"), py::arg("side"), py::arg("price"), py::arg("qty"), py::arg("timestamp") = 0)
        .def("add_market", [](OrderBook& book, OrderId id, Side side, Qty qty, Timestamp ts) {
            return book.add_market(id, side, qty, ts);
        }, py::arg("id"), py::arg("side"), py::arg("qty"), py::arg("timestamp") = 0)
        .def("cancel", &OrderBook::cancel, py::arg("id"))
        .def("modify", [](OrderBook& book, OrderId id, Qty new_qty, Timestamp ts) {
            return book.modify(id, new_qty, ts);
        }, py::arg("id"), py::arg("new_qty"), py::arg("timestamp") = 0)
        .def("has_bid", &OrderBook::has_bid)
        .def("has_ask", &OrderBook::has_ask)
        .def("best_bid", &OrderBook::best_bid)
        .def("best_ask", &OrderBook::best_ask)
        .def("spread", &OrderBook::spread)
        .def("mid", &OrderBook::mid)
        .def("volume_at_price", &OrderBook::volume_at_price, py::arg("side"), py::arg("price"))
        .def("depth", [](const OrderBook& book, Side side, size_t n) {
            return book.depth(side, n);
        }, py::arg("side"), py::arg("n"))
        .def("find_order", &OrderBook::find_order, py::arg("id"))
        .def("clear", &OrderBook::clear)
        .def("resting_order_count", &OrderBook::resting_order_count)
        .def("assert_invariants", &OrderBook::assert_invariants);

    // Simulation Config
    py::class_<SimulationConfig>(m, "SimulationConfig")
        .def(py::init<>())
        .def_readwrite("latency_ns", &SimulationConfig::latency_ns)
        .def_readwrite("maker_fee_bps", &SimulationConfig::maker_fee_bps)
        .def_readwrite("taker_fee_bps", &SimulationConfig::taker_fee_bps)
        .def_readwrite("cancel_attribution", &SimulationConfig::cancel_attribution)
        .def_readwrite("tick_size", &SimulationConfig::tick_size)
        .def_readwrite("lot_size", &SimulationConfig::lot_size);

    // Simulation Results
    py::class_<SimulationResults>(m, "SimulationResults")
        .def_readonly("total_pnl", &SimulationResults::total_pnl)
        .def_readonly("spread_capture_pnl", &SimulationResults::spread_capture_pnl)
        .def_readonly("inventory_pnl", &SimulationResults::inventory_pnl)
        .def_readonly("total_fees", &SimulationResults::total_fees)
        .def_readonly("sharpe_ratio", &SimulationResults::sharpe_ratio)
        .def_readonly("max_drawdown", &SimulationResults::max_drawdown)
        .def_readonly("final_inventory", &SimulationResults::final_inventory)
        .def_readonly("fill_rate", &SimulationResults::fill_rate)
        .def_readonly("total_fills_count", &SimulationResults::total_fills_count)
        .def_readonly("avg_adverse_selection_1s_bps", &SimulationResults::avg_adverse_selection_1s_bps)
        .def_readonly("avg_adverse_selection_10s_bps", &SimulationResults::avg_adverse_selection_10s_bps);
}
