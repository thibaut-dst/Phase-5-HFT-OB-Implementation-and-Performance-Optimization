// hft_benchmark — measures add / modify / delete / lookup throughput for both
// the basic and optimised order books across six order-volume scales.
//
// Outputs:
//   stdout  — formatted table
//   results/benchmark.csv — machine-readable CSV for the Python chart

#include <iostream>
#include <fstream>
#include <random>
#include <string>
#include <vector>
#include <iomanip>
#include <filesystem>

#include "OrderBook.hpp"
#include "OptimizedOrderBook.hpp"
#include "Benchmark.hpp"

// ─── Order generator ──────────────────────────────────────────────────────────

struct GeneratedOrder {
    std::string id;
    double      price;
    int         quantity;
    bool        isBuy;
};

static std::vector<GeneratedOrder> generateOrders(int n, unsigned seed = 42) {
    std::mt19937                          rng(seed);
    std::uniform_real_distribution<double> priceDist(50.0, 150.0);
    std::uniform_int_distribution<int>    qtyDist(1, 500);
    std::bernoulli_distribution           sideDist(0.5);

    std::vector<GeneratedOrder> orders;
    orders.reserve(n);
    for (int i = 0; i < n; ++i) {
        orders.push_back({
            "ORD" + std::to_string(i),
            priceDist(rng),
            qtyDist(rng),
            sideDist(rng)
        });
    }
    return orders;
}

// ─── Per-scale benchmark ──────────────────────────────────────────────────────

struct ScaleResult {
    int    n;
    double basicAdd,    optAdd;
    double basicModify, optModify;
    double basicDelete, optDelete;
    double basicLookup, optLookup;
};

static ScaleResult benchmarkScale(int n) {
    auto orders = generateOrders(n);

    // ── Basic OrderBook ───────────────────────────────────────────────────────

    double basicAdd, basicModify, basicDelete, basicLookup;
    {
        OrderBook book;

        auto addR = runBenchmark("Basic add", n, [&] {
            for (auto& o : orders)
                book.addOrder(o.id, o.price, o.quantity, o.isBuy);
        });
        basicAdd = addR.totalSeconds;
        printResult(addR);

        auto modR = runBenchmark("Basic modify", n, [&] {
            for (auto& o : orders)
                book.modifyOrder(o.id, o.price * 1.001, o.quantity);
        });
        basicModify = modR.totalSeconds;
        printResult(modR);

        auto lookR = runBenchmark("Basic lookup", n, [&] {
            volatile bool found = false;
            for (auto& o : orders)
                found = book.hasOrder(o.id);
            (void)found;
        });
        basicLookup = lookR.totalSeconds;
        printResult(lookR);

        auto delR = runBenchmark("Basic delete", n, [&] {
            for (auto& o : orders)
                book.deleteOrder(o.id);
        });
        basicDelete = delR.totalSeconds;
        printResult(delR);
    }

    // ── Optimised OrderBook ───────────────────────────────────────────────────

    double optAdd, optModify, optDelete, optLookup;
    {
        OptimizedOrderBook book(static_cast<std::size_t>(n) * 2);

        auto addR = runBenchmark("Optimised add", n, [&] {
            for (auto& o : orders)
                book.addOrder(o.id, o.price, o.quantity, o.isBuy);
        });
        optAdd = addR.totalSeconds;
        printResult(addR);

        auto modR = runBenchmark("Optimised modify", n, [&] {
            for (auto& o : orders)
                book.modifyOrder(o.id, o.price * 1.001, o.quantity);
        });
        optModify = modR.totalSeconds;
        printResult(modR);

        auto lookR = runBenchmark("Optimised lookup", n, [&] {
            volatile bool found = false;
            for (auto& o : orders)
                found = book.hasOrder(o.id);
            (void)found;
        });
        optLookup = lookR.totalSeconds;
        printResult(lookR);

        auto delR = runBenchmark("Optimised delete", n, [&] {
            for (auto& o : orders)
                book.deleteOrder(o.id);
        });
        optDelete = delR.totalSeconds;
        printResult(delR);
    }

    return {n, basicAdd, optAdd, basicModify, optModify, basicDelete, optDelete, basicLookup, optLookup};
}

// ─── Entry point ──────────────────────────────────────────────────────────────

int main() {
    const std::vector<int> scales = {1'000, 5'000, 10'000, 50'000, 100'000, 500'000};

    std::cout << "\n╔══════════════════════════════════════════════════════════════════════════╗\n";
    std::cout <<   "║          HFT Order Book — Performance Benchmark                          ║\n";
    std::cout <<   "╚══════════════════════════════════════════════════════════════════════════╝\n\n";

    std::cout << std::left  << std::setw(32) << "Operation"
              << std::right << std::setw(10) << "Orders"
              << std::setw(16) << "Total time"
              << std::setw(20) << "Throughput"
              << std::setw(14) << "Latency/op"
              << '\n';
    printSeparator();

    std::vector<ScaleResult> results;
    results.reserve(scales.size());

    for (int n : scales) {
        std::cout << "\n[ N = " << n << " ]\n";
        printSeparator();
        results.push_back(benchmarkScale(n));
    }

    // ── Write CSV ─────────────────────────────────────────────────────────────
    std::filesystem::create_directories("results");
    std::ofstream csv("results/benchmark.csv");
    csv << "n,basic_add,opt_add,basic_modify,opt_modify,basic_delete,opt_delete,basic_lookup,opt_lookup\n";
    csv << std::fixed << std::setprecision(9);
    for (auto& r : results) {
        csv << r.n         << ','
            << r.basicAdd  << ',' << r.optAdd    << ','
            << r.basicModify << ',' << r.optModify << ','
            << r.basicDelete << ',' << r.optDelete << ','
            << r.basicLookup << ',' << r.optLookup << '\n';
    }
    csv.close();

    std::cout << "\n✓ Results written to results/benchmark.csv\n"
              << "  Run scripts/plot_performance.py to generate the chart.\n\n";
    return 0;
}
