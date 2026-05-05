// Stress test — subjects both order books to extreme randomised workloads and
// validates internal consistency after each phase.
//
// Phases:
//   1. Heavy insert   — 500 000 random orders
//   2. Mixed workload — 200 000 random add / modify / delete operations
//   3. Churn          — rapid add-then-delete to expose pool / memory leaks
//   4. Matching storm — 100 000 aggressive crossing orders
//   5. Optimised 1M   — scalability test for OptimizedOrderBook
//
// Run with:  ./hft_stress

#include <iostream>
#include <iomanip>
#include <random>
#include <string>
#include <vector>
#include <cassert>
#include <chrono>

#include "OrderBook.hpp"
#include "OptimizedOrderBook.hpp"
#include "Benchmark.hpp"

// ─── RNG helpers ──────────────────────────────────────────────────────────────

struct RNG {
    std::mt19937                           eng;
    std::uniform_real_distribution<double> price{50.0, 150.0};
    std::uniform_int_distribution<int>     qty{1, 500};
    std::uniform_int_distribution<int>     side{0, 1};
    std::uniform_int_distribution<int>     op{0, 2};

    explicit RNG(unsigned seed = 42) : eng(seed) {}

    double nextPrice()            { return price(eng); }
    int    nextQty()              { return qty(eng); }
    bool   nextSide()             { return side(eng) == 1; }
    int    nextOp()               { return op(eng); }
    int    nextInt(int lo, int hi){
        return std::uniform_int_distribution<int>(lo, hi)(eng);
    }
};

// ─── Consistency checks ───────────────────────────────────────────────────────

// O(n) walk — only called once per phase, not inside the hot loop.
static void checkConsistency(const OrderBook& book,
                             const std::vector<std::string>& liveVec,
                             const std::string& phase) {
    if (book.orderCount() != liveVec.size()) {
        std::cerr << "CONSISTENCY FAIL in " << phase
                  << ": book.orderCount()=" << book.orderCount()
                  << " but liveVec.size()=" << liveVec.size() << "\n";
        std::exit(1);
    }
    for (auto& id : liveVec) {
        if (!book.hasOrder(id)) {
            std::cerr << "CONSISTENCY FAIL in " << phase
                      << ": order " << id << " missing from book\n";
            std::exit(1);
        }
    }
    std::cout << "  [" << phase << "] consistency OK — "
              << liveVec.size() << " live orders\n";
}

// ─── Phase 1: Heavy insert ────────────────────────────────────────────────────

static void phaseHeavyInsert() {
    std::cout << "\n-- Phase 1: Heavy insert (500 000 orders) ---------------------\n";
    constexpr int N = 500'000;
    RNG rng(1111);

    std::vector<std::string> liveVec;
    liveVec.reserve(N);

    OrderBook book;

    auto result = runBenchmark("insert 500k", N, [&] {
        for (int i = 0; i < N; ++i) {
            std::string id = "ORD" + std::to_string(i);
            book.addOrder(id, rng.nextPrice(), rng.nextQty(), rng.nextSide());
            liveVec.push_back(id);
        }
    });
    printResult(result);
    checkConsistency(book, liveVec, "heavy insert");
}

// ─── Phase 2: Mixed workload ──────────────────────────────────────────────────
//
// Uses a std::vector<string> for O(1) random access and swap-and-pop deletion,
// avoiding the O(n) std::advance cost that unordered_set iteration would incur.

static void phaseMixedWorkload() {
    std::cout << "\n-- Phase 2: Mixed workload (200 000 operations) ---------------\n";
    constexpr int SEED_ORDERS = 50'000;
    constexpr int OPS         = 200'000;
    RNG rng(2222);

    OrderBook book;
    std::vector<std::string> liveVec;
    liveVec.reserve(SEED_ORDERS * 2);

    // Seed the book.
    for (int i = 0; i < SEED_ORDERS; ++i) {
        std::string id = "S" + std::to_string(i);
        book.addOrder(id, rng.nextPrice(), rng.nextQty(), rng.nextSide());
        liveVec.push_back(id);
    }

    int nextId = SEED_ORDERS;
    int adds = 0, mods = 0, dels = 0;

    auto result = runBenchmark("mixed 200k ops", OPS, [&] {
        for (int i = 0; i < OPS; ++i) {
            const int op = rng.nextOp();

            if (op == 0 || liveVec.empty()) {
                // Add
                std::string id = "M" + std::to_string(nextId++);
                book.addOrder(id, rng.nextPrice(), rng.nextQty(), rng.nextSide());
                liveVec.push_back(id);
                ++adds;

            } else if (op == 1) {
                // Modify a random live order — O(1) via index.
                int idx = rng.nextInt(0, static_cast<int>(liveVec.size()) - 1);
                book.modifyOrder(liveVec[idx], rng.nextPrice(), rng.nextQty());
                ++mods;

            } else {
                // Delete a random live order — swap-and-pop keeps liveVec dense.
                int idx = rng.nextInt(0, static_cast<int>(liveVec.size()) - 1);
                book.deleteOrder(liveVec[idx]);
                liveVec[idx] = liveVec.back();
                liveVec.pop_back();
                ++dels;
            }
        }
    });

    printResult(result);
    std::cout << "  ops breakdown: add=" << adds
              << "  modify=" << mods << "  delete=" << dels << '\n';
    checkConsistency(book, liveVec, "mixed workload");
}

// ─── Phase 3: Churn (rapid add/delete) ───────────────────────────────────────

static void phaseChurn() {
    std::cout << "\n-- Phase 3: Churn — add then delete (100k pairs) --------------\n";
    constexpr int N = 100'000;
    RNG rng(3333);

    {
        OrderBook book;
        auto r = runBenchmark("Basic churn", N, [&] {
            for (int i = 0; i < N; ++i) {
                std::string id = "C" + std::to_string(i);
                book.addOrder(id, rng.nextPrice(), rng.nextQty(), rng.nextSide());
                book.deleteOrder(id);
            }
        });
        printResult(r);
        assert(book.orderCount() == 0 && "Basic book should be empty after churn");
    }

    rng = RNG(3333);
    {
        OptimizedOrderBook book(N * 2);
        auto r = runBenchmark("Optimised churn", N, [&] {
            for (int i = 0; i < N; ++i) {
                std::string id = "C" + std::to_string(i);
                book.addOrder(id, rng.nextPrice(), rng.nextQty(), rng.nextSide());
                book.deleteOrder(id);
            }
        });
        printResult(r);
        assert(book.orderCount() == 0 && "Optimised book should be empty after churn");
    }

    std::cout << "  Churn OK — both books empty after " << N << " add/delete pairs\n";
}

// ─── Phase 4: Matching storm ──────────────────────────────────────────────────

static void phaseMatchingStorm() {
    std::cout << "\n-- Phase 4: Matching storm (100k crossing orders) -------------\n";
    constexpr int N = 100'000;
    RNG rng(4444);

    OrderBook book;
    int totalTrades = 0;

    // Pre-load a liquid book.
    for (int i = 0; i < 1000; ++i) {
        book.addOrder("REST-BID-" + std::to_string(i),
                      99.00 + (i % 10) * 0.01, 200, true);
        book.addOrder("REST-ASK-" + std::to_string(i),
                      101.00 + (i % 10) * 0.01, 200, false);
    }

    auto r = runBenchmark("matching storm", N, [&] {
        for (int i = 0; i < N; ++i) {
            bool   isBuy = (i % 2 == 0);
            double price = isBuy ? 101.50 : 98.50;
            int    qty   = rng.nextQty();
            std::string id = "AGG-" + std::to_string(i);

            auto trades = book.matchOrder(id, price, qty, isBuy);
            totalTrades += static_cast<int>(trades.size());
        }
    });
    printResult(r);
    std::cout << "  Total trades executed: " << totalTrades << '\n';
}

// ─── Phase 5: Optimised book scalability ──────────────────────────────────────

static void phaseOptimisedScalability() {
    std::cout << "\n-- Phase 5: Optimised book — 1 000 000 orders -----------------\n";
    constexpr int N = 1'000'000;
    RNG rng(5555);

    OptimizedOrderBook book(static_cast<std::size_t>(N) + 16);

    auto r = runBenchmark("Optimised insert 1M", N, [&] {
        for (int i = 0; i < N; ++i) {
            book.addOrder("O" + std::to_string(i),
                          rng.nextPrice(), rng.nextQty(), rng.nextSide());
        }
    });
    printResult(r);

    std::cout << "  Live orders: " << book.orderCount()
              << "  atomic total: " << book.totalAdded() << '\n';
    assert(book.orderCount() == static_cast<std::size_t>(N));
    std::cout << "  Scalability OK\n";
}

// ─── Entry point ──────────────────────────────────────────────────────────────

int main() {
    std::cout << "\n╔══════════════════════════════════════════════════════════════╗\n";
    std::cout <<   "║           Phase 5 — Stress Test Suite                       ║\n";
    std::cout <<   "╚══════════════════════════════════════════════════════════════╝\n";

    printSeparator();
    std::cout << std::left  << std::setw(32) << "Operation"
              << std::right << std::setw(10) << "Orders"
              << std::setw(16) << "Total time"
              << std::setw(20) << "Throughput"
              << std::setw(14) << "Latency/op"
              << '\n';
    printSeparator();

    phaseHeavyInsert();
    phaseMixedWorkload();
    phaseChurn();
    phaseMatchingStorm();
    phaseOptimisedScalability();

    std::cout << "\n  ✓ ALL STRESS TESTS PASSED\n\n";
    return 0;
}
