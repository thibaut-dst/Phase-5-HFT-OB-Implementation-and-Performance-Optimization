// hft_main — interactive demonstration of the Phase 5 HFT order book.
//
// Shows:
//   1. Manual order insertion, modification, deletion on both book types.
//   2. Price-crossing match with trade generation.
//   3. Mini single-scale benchmark to illustrate the optimisation gain.

#include <iostream>
#include <iomanip>
#include <random>
#include <string>
#include <vector>

#include "OrderBook.hpp"
#include "OptimizedOrderBook.hpp"
#include "Benchmark.hpp"

// ─── Helpers ──────────────────────────────────────────────────────────────────

static void section(const std::string& title) {
    const int width = 70;
    int pad = width - static_cast<int>(title.size()) - 5;
    if (pad < 0) pad = 0;
    std::cout << "\n+-- " << title << " " << std::string(pad, '-') << "+\n";
}

static void printTrades(const std::vector<Trade>& trades) {
    if (trades.empty()) {
        std::cout << "  (no trades)\n";
        return;
    }
    std::cout << "  " << trades.size() << " trade(s) executed:\n";
    for (auto& t : trades) {
        std::cout << "    BUY  " << std::setw(10) << t.buyOrderId
                  << "  <->  SELL " << std::setw(10) << t.sellOrderId
                  << "  @ " << std::fixed << std::setprecision(2) << t.price
                  << "  qty=" << t.quantity
                  << "  latency=" << t.latencyNs << " ns\n";
    }
}

// ─── Demo 1 : basic order book ────────────────────────────────────────────────

static void demoBasicOrderBook() {
    section("Basic OrderBook — add / modify / delete");

    OrderBook book;

    // Populate resting orders on both sides.
    book.addOrder("BID-A", 100.00, 200, true);
    book.addOrder("BID-B", 100.50, 150, true);
    book.addOrder("BID-C",  99.75,  80, true);
    book.addOrder("ASK-A", 101.00, 100, false);
    book.addOrder("ASK-B", 101.50, 250, false);
    book.addOrder("ASK-C", 102.00,  60, false);

    std::cout << "  After initial population:\n";
    book.printTop(3);
    std::cout << "  Live orders: " << book.orderCount() << "\n";

    // Modify BID-B to a higher price / new quantity.
    book.modifyOrder("BID-B", 100.75, 180);
    std::cout << "  After modifyOrder(BID-B, 100.75, 180):\n";
    book.printTop(3);

    // Delete an ask.
    book.deleteOrder("ASK-A");
    std::cout << "  After deleteOrder(ASK-A):\n";
    book.printTop(3);
    std::cout << "  Live orders: " << book.orderCount() << "\n";
}

// ─── Demo 2 : price-crossing matching ────────────────────────────────────────

static void demoMatching() {
    section("Price-crossing match — aggressive order crosses resting orders");

    OrderBook book;

    // Resting asks at three levels.
    book.addOrder("SELL-1", 100.10, 100, false);
    book.addOrder("SELL-2", 100.20, 200, false);
    book.addOrder("SELL-3", 100.50,  50, false);

    std::cout << "  Resting asks:\n";
    book.printTop(5);

    // Aggressive buy at 100.25 → should match against SELL-1 and SELL-2
    // partially (total available below 100.25 = 100 + 200 = 300; we want 250).
    auto trades = book.matchOrder("AGG-BUY", 100.25, 250, true);
    std::cout << "  matchOrder(AGG-BUY, price=100.25, qty=250, buy=true):\n";
    printTrades(trades);

    std::cout << "  Remaining book:\n";
    book.printTop(5);
}

// ─── Demo 3 : optimised order book ───────────────────────────────────────────

static void demoOptimizedOrderBook() {
    section("OptimizedOrderBook — FNV hash + memory pool + atomic counter");

    OptimizedOrderBook book(1024);

    book.addOrder("OPT-BID-1", 200.00, 300, true);
    book.addOrder("OPT-BID-2", 200.50, 150, true);
    book.addOrder("OPT-ASK-1", 201.00, 200, false);
    book.addOrder("OPT-ASK-2", 201.75, 100, false);

    std::cout << "  Initial state:\n";
    book.printTop(4);

    // Batch insertion via loop-unrolled processOrderBatch.
    std::vector<OptimizedOrderBook::OrderSpec> batch;
    for (int i = 0; i < 10; ++i) {
        batch.push_back({"BATCH-" + std::to_string(i), 200.25 + i * 0.01,
                         50 + i * 5, (i % 2 == 0)});
    }
    book.processOrderBatch(batch);

    std::cout << "  After batch of 10 orders:\n";
    book.printTop(5);
    std::cout << "  Total orders ever submitted (atomic): " << book.totalAdded() << "\n";
    std::cout << "  Live order count (pool): "              << book.orderCount() << "\n";
}

// ─── Demo 4 : mini benchmark (10 000 orders) ─────────────────────────────────

static void demoMiniBenchmark() {
    section("Mini benchmark — 10 000 orders (add throughput)");

    constexpr int N = 10'000;

    std::mt19937                           rng(0xDEADBEEF);
    std::uniform_real_distribution<double> priceDist(50.0, 150.0);
    std::uniform_int_distribution<int>     qtyDist(1, 500);

    std::vector<std::string> ids(N);
    std::vector<double>      prices(N);
    std::vector<int>         qtys(N);
    for (int i = 0; i < N; ++i) {
        ids[i]    = "ORD" + std::to_string(i);
        prices[i] = priceDist(rng);
        qtys[i]   = qtyDist(rng);
    }

    // Basic book.
    auto basicResult = runBenchmark("Basic add (10k)", N, [&] {
        OrderBook book;
        for (int i = 0; i < N; ++i)
            book.addOrder(ids[i], prices[i], qtys[i], i % 2 == 0);
    });
    printResult(basicResult);

    // Optimised book.
    auto optResult = runBenchmark("Optimised add (10k)", N, [&] {
        OptimizedOrderBook book(N * 2);
        for (int i = 0; i < N; ++i)
            book.addOrder(ids[i], prices[i], qtys[i], i % 2 == 0);
    });
    printResult(optResult);

    double speedup = basicResult.totalSeconds / optResult.totalSeconds;
    std::cout << "\n  Speedup (optimised vs basic): "
              << std::fixed << std::setprecision(2) << speedup << "×\n";
}

// ─── Entry point ──────────────────────────────────────────────────────────────

int main() {
    std::cout << "\n╔══════════════════════════════════════════════════════════════╗\n";
    std::cout <<   "║      Phase 5 — HFT Order Book Implementation Demo           ║\n";
    std::cout <<   "╚══════════════════════════════════════════════════════════════╝\n";

    demoBasicOrderBook();
    demoMatching();
    demoOptimizedOrderBook();

    std::cout << '\n';
    printSeparator();
    std::cout << std::left << std::setw(32) << "Operation"
              << std::right << std::setw(10) << "Orders"
              << std::setw(16) << "Total time"
              << std::setw(20) << "Throughput"
              << std::setw(14) << "Latency/op"
              << '\n';
    printSeparator();

    demoMiniBenchmark();

    std::cout << "\n  Run hft_benchmark for full multi-scale results.\n\n";
    return 0;
}
