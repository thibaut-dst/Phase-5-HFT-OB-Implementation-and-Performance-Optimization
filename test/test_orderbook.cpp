// Unit tests for OrderBook and OptimizedOrderBook.
//
// Each test is a self-contained function that asserts correct behaviour.
// Run with:  ./hft_tests
// Expected:  all tests pass, "ALL TESTS PASSED" printed at the end.

#include <iostream>
#include <cassert>
#include <string>
#include <vector>
#include <cmath>

#include "OrderBook.hpp"
#include "OptimizedOrderBook.hpp"

// ─── Tiny test framework ──────────────────────────────────────────────────────

static int g_passed = 0;
static int g_failed = 0;

#define ASSERT_TRUE(expr)                                          \
    do {                                                            \
        if (!(expr)) {                                              \
            std::cerr << "  FAIL  " << __func__ << "  line "       \
                      << __LINE__ << ": " #expr "\n";               \
            ++g_failed;                                             \
            return;                                                  \
        }                                                           \
    } while (false)

#define ASSERT_EQ(a, b) ASSERT_TRUE((a) == (b))

#define RUN(fn)                                    \
    do {                                            \
        std::cout << "  " #fn " ... ";              \
        fn();                                       \
        if (g_failed == prevFailed) {               \
            std::cout << "OK\n";                    \
            ++g_passed;                             \
        }                                           \
    } while (false)

// ─── OrderBook tests ──────────────────────────────────────────────────────────

static void test_addOrder_basic() {
    OrderBook book;
    book.addOrder("ORD001", 50.10, 100, true);

    ASSERT_TRUE(book.hasOrder("ORD001"));
    ASSERT_EQ(book.orderCount(), 1u);
}

static void test_addOrder_separatesSides() {
    OrderBook book;
    book.addOrder("B1", 99.00, 50, true);
    book.addOrder("A1", 101.00, 50, false);

    ASSERT_EQ(book.bidLevels(), 1u);
    ASSERT_EQ(book.askLevels(), 1u);
    ASSERT_EQ(book.orderCount(), 2u);
}

static void test_addOrder_samePriceLevel() {
    OrderBook book;
    book.addOrder("B1", 100.0, 100, true);
    book.addOrder("B2", 100.0, 200, true);
    book.addOrder("B3", 100.0, 300, true);

    ASSERT_EQ(book.orderCount(), 3u);
    ASSERT_EQ(book.bidLevels(), 1u);  // all share one price level
}

static void test_addOrder_duplicateId_replaces() {
    OrderBook book;
    book.addOrder("ORD1", 100.0, 100, true);
    book.addOrder("ORD1", 101.0, 200, true); // same ID, different params

    ASSERT_EQ(book.orderCount(), 1u); // still only one order
    ASSERT_TRUE(book.hasOrder("ORD1"));
}

static void test_modifyOrder_changesPrice() {
    OrderBook book;
    book.addOrder("ORD1", 100.0, 100, true);
    book.modifyOrder("ORD1", 105.0, 150);

    ASSERT_TRUE(book.hasOrder("ORD1"));
    ASSERT_EQ(book.orderCount(), 1u);
    // Old price level must be gone.
    ASSERT_EQ(book.bidLevels(), 1u);
    auto bid = book.bestBid();
    ASSERT_TRUE(bid.has_value());
    ASSERT_TRUE(std::abs(*bid - 105.0) < 1e-9);
}

static void test_modifyOrder_nonExistentId_noOp() {
    OrderBook book;
    book.addOrder("ORD1", 100.0, 100, true);
    book.modifyOrder("GHOST", 50.0, 50); // should not crash or corrupt
    ASSERT_EQ(book.orderCount(), 1u);
}

static void test_deleteOrder_removesOrder() {
    OrderBook book;
    book.addOrder("ORD001", 50.10, 100, true);
    book.deleteOrder("ORD001");

    ASSERT_TRUE(!book.hasOrder("ORD001"));
    ASSERT_EQ(book.orderCount(), 0u);
}

static void test_deleteOrder_cleansEmptyLevel() {
    OrderBook book;
    book.addOrder("B1", 100.0, 100, true);
    book.deleteOrder("B1");

    ASSERT_EQ(book.bidLevels(), 0u); // level should be pruned
}

static void test_deleteOrder_nonExistentId_noOp() {
    OrderBook book;
    book.addOrder("ORD1", 100.0, 100, true);
    book.deleteOrder("GHOST");
    ASSERT_EQ(book.orderCount(), 1u);
}

static void test_bestBid_descending() {
    OrderBook book;
    book.addOrder("B1", 100.0, 100, true);
    book.addOrder("B2", 101.0, 100, true);
    book.addOrder("B3",  99.0, 100, true);

    auto best = book.bestBid();
    ASSERT_TRUE(best.has_value());
    ASSERT_TRUE(std::abs(*best - 101.0) < 1e-9); // highest bid wins
}

static void test_bestAsk_ascending() {
    OrderBook book;
    book.addOrder("A1", 103.0, 100, false);
    book.addOrder("A2", 101.0, 100, false);
    book.addOrder("A3", 102.0, 100, false);

    auto best = book.bestAsk();
    ASSERT_TRUE(best.has_value());
    ASSERT_TRUE(std::abs(*best - 101.0) < 1e-9); // lowest ask wins
}

static void test_spread() {
    OrderBook book;
    book.addOrder("B1", 100.0, 100, true);
    book.addOrder("A1", 101.0, 100, false);

    auto sp = book.spread();
    ASSERT_TRUE(sp.has_value());
    ASSERT_TRUE(std::abs(*sp - 1.0) < 1e-9);
}

static void test_spread_emptyBook() {
    OrderBook book;
    ASSERT_TRUE(!book.spread().has_value());
}

// ─── Matching tests ───────────────────────────────────────────────────────────

static void test_matchOrder_fullFill() {
    OrderBook book;
    book.addOrder("SELL-1", 100.0, 100, false); // resting ask

    // Aggressive buy at 100.0 for exactly 100 shares.
    auto trades = book.matchOrder("BUY-AGG", 100.0, 100, true);

    ASSERT_EQ(trades.size(), 1u);
    ASSERT_EQ(trades[0].quantity, 100);
    ASSERT_TRUE(!book.hasOrder("SELL-1")); // fully consumed
    ASSERT_EQ(book.orderCount(), 0u);     // aggressive order fully filled
}

static void test_matchOrder_partialFill() {
    OrderBook book;
    book.addOrder("SELL-1", 100.0, 50, false);  // only 50 available

    auto trades = book.matchOrder("BUY-AGG", 100.0, 100, true);

    ASSERT_EQ(trades.size(), 1u);
    ASSERT_EQ(trades[0].quantity, 50);
    ASSERT_TRUE(book.hasOrder("BUY-AGG")); // 50 residual rests in book
}

static void test_matchOrder_noCross() {
    OrderBook book;
    book.addOrder("SELL-1", 105.0, 100, false); // ask above our buy limit

    auto trades = book.matchOrder("BUY-AGG", 100.0, 100, true);

    ASSERT_TRUE(trades.empty());
    ASSERT_TRUE(book.hasOrder("BUY-AGG")); // rests passively
    ASSERT_TRUE(book.hasOrder("SELL-1"));
}

static void test_matchOrder_sweepMultipleLevels() {
    OrderBook book;
    book.addOrder("A1", 100.0, 100, false);
    book.addOrder("A2", 100.5, 100, false);
    book.addOrder("A3", 101.0, 100, false);

    // Buy at 101.0 for 250: should sweep A1 + A2 + part of A3.
    auto trades = book.matchOrder("BUY-AGG", 101.0, 250, true);

    ASSERT_EQ(trades.size(), 3u);
    ASSERT_EQ(trades[0].quantity + trades[1].quantity + trades[2].quantity, 250);
    ASSERT_TRUE(!book.hasOrder("A1"));
    ASSERT_TRUE(!book.hasOrder("A2"));
    ASSERT_TRUE(book.hasOrder("A3")); // partially filled, residual rests
}

// ─── OptimizedOrderBook tests ─────────────────────────────────────────────────

static void test_opt_addOrder() {
    OptimizedOrderBook book(128);
    book.addOrder("ORD001", 50.10, 100, true);

    ASSERT_TRUE(book.hasOrder("ORD001"));
    ASSERT_EQ(book.orderCount(), 1u);
}

static void test_opt_modifyOrder() {
    OptimizedOrderBook book(128);
    book.addOrder("ORD1", 100.0, 100, true);
    book.modifyOrder("ORD1", 105.0, 150);

    ASSERT_TRUE(book.hasOrder("ORD1"));
    ASSERT_EQ(book.orderCount(), 1u);
    auto bid = book.bestBid();
    ASSERT_TRUE(bid.has_value());
    ASSERT_TRUE(std::abs(*bid - 105.0) < 1e-9);
}

static void test_opt_deleteOrder() {
    OptimizedOrderBook book(128);
    book.addOrder("ORD1", 100.0, 100, true);
    book.deleteOrder("ORD1");

    ASSERT_TRUE(!book.hasOrder("ORD1"));
    ASSERT_EQ(book.orderCount(), 0u);
}

static void test_opt_atomicCounter() {
    OptimizedOrderBook book(128);
    book.addOrder("A", 100.0, 100, true);
    book.addOrder("B", 101.0, 100, true);
    book.addOrder("C", 102.0, 100, false);
    book.deleteOrder("A");
    book.addOrder("D", 103.0, 100, false);

    // Counter tracks total ever submitted, not current live count.
    ASSERT_EQ(book.totalAdded(), 4);
    ASSERT_EQ(book.orderCount(), 3u);
}

static void test_opt_processOrderBatch() {
    OptimizedOrderBook book(64);

    std::vector<OptimizedOrderBook::OrderSpec> batch;
    for (int i = 0; i < 10; ++i) {
        batch.push_back({"BATCH-" + std::to_string(i),
                         100.0 + i * 0.1, 50 + i, (i % 2 == 0)});
    }
    book.processOrderBatch(batch);

    ASSERT_EQ(book.orderCount(), 10u);
    ASSERT_EQ(book.totalAdded(), 10);
}

static void test_opt_matchOrder() {
    OptimizedOrderBook book(64);
    book.addOrder("S1", 100.0, 100, false);

    auto trades = book.matchOrder("B1", 100.0, 100, true);
    ASSERT_EQ(trades.size(), 1u);
    ASSERT_EQ(trades[0].quantity, 100);
    ASSERT_EQ(book.orderCount(), 0u);
}

static void test_opt_poolRecycling() {
    // Verifies that the MemoryPool reuses freed slots correctly.
    OptimizedOrderBook book(8);

    for (int i = 0; i < 8; ++i)
        book.addOrder("O" + std::to_string(i), 100.0 + i, 10, true);
    for (int i = 0; i < 8; ++i)
        book.deleteOrder("O" + std::to_string(i));

    // Re-add using the recycled pool slots.
    for (int i = 0; i < 8; ++i)
        book.addOrder("N" + std::to_string(i), 200.0 + i, 20, false);

    ASSERT_EQ(book.orderCount(), 8u);
}

// ─── Main ─────────────────────────────────────────────────────────────────────

int main() {
    std::cout << "\n╔══════════════════════════════════════════════════════════════╗\n";
    std::cout <<   "║           Phase 5 — Unit Test Suite                         ║\n";
    std::cout <<   "╚══════════════════════════════════════════════════════════════╝\n\n";

    std::cout << "── OrderBook ──────────────────────────────────────────────────\n";
    int prevFailed = g_failed;
    RUN(test_addOrder_basic);
    RUN(test_addOrder_separatesSides);
    RUN(test_addOrder_samePriceLevel);
    RUN(test_addOrder_duplicateId_replaces);
    RUN(test_modifyOrder_changesPrice);
    RUN(test_modifyOrder_nonExistentId_noOp);
    RUN(test_deleteOrder_removesOrder);
    RUN(test_deleteOrder_cleansEmptyLevel);
    RUN(test_deleteOrder_nonExistentId_noOp);
    RUN(test_bestBid_descending);
    RUN(test_bestAsk_ascending);
    RUN(test_spread);
    RUN(test_spread_emptyBook);

    std::cout << "\n── Matching engine ─────────────────────────────────────────────\n";
    RUN(test_matchOrder_fullFill);
    RUN(test_matchOrder_partialFill);
    RUN(test_matchOrder_noCross);
    RUN(test_matchOrder_sweepMultipleLevels);

    std::cout << "\n── OptimizedOrderBook ──────────────────────────────────────────\n";
    RUN(test_opt_addOrder);
    RUN(test_opt_modifyOrder);
    RUN(test_opt_deleteOrder);
    RUN(test_opt_atomicCounter);
    RUN(test_opt_processOrderBatch);
    RUN(test_opt_matchOrder);
    RUN(test_opt_poolRecycling);

    std::cout << "\n──────────────────────────────────────────────────────────────\n";
    std::cout << "  Passed: " << g_passed << "  |  Failed: " << g_failed << '\n';

    if (g_failed == 0)
        std::cout << "\n  ✓ ALL TESTS PASSED\n\n";
    else
        std::cout << "\n  ✗ SOME TESTS FAILED\n\n";

    return g_failed == 0 ? 0 : 1;
}
