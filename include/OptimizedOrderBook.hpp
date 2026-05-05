#pragma once

#include <map>
#include <unordered_map>
#include <string>
#include <vector>
#include <atomic>
#include <functional>
#include <optional>
#include <cstddef>

#include "Order.hpp"
#include "MemoryPool.hpp"
#include "OrderBook.hpp"

// ─── FNV-1a string hash ───────────────────────────────────────────────────────
//
// std::hash<std::string> is often SipHash on GCC/Clang (good security, slower).
// FNV-1a is branch-free and compiles to a tight multiply-xor loop — typically
// 2–4× faster for short strings at the cost of weaker avalanche.
struct FNVHash {
    std::size_t operator()(const std::string& s) const noexcept {
        std::size_t h = 14695981039346656037ULL;
        for (unsigned char c : s) {
            h ^= c;
            h *= 1099511628211ULL;
        }
        return h;
    }
};

// ─── Optimized Order Book ─────────────────────────────────────────────────────
//
// Same interface as OrderBook with four targeted optimisations:
//
//   1. FNV-1a hash  — fewer collisions → shorter probe sequences in level maps.
//   2. MemoryPool   — all Order objects live in a pre-allocated slab; no
//                     per-order heap allocation at runtime.
//   3. Atomic counter — lock-free order tracking (no mutex overhead).
//   4. Batch API    — processOrderBatch() uses manual 2-wide loop unrolling
//                     to reduce branch predictor pressure on the hot path.

class OptimizedOrderBook {
public:
    // Level map keyed by string with the fast FNV hash.
    using LevelMap  = std::unordered_map<std::string, Order*, FNVHash>;
    using BidSide   = std::map<double, LevelMap, std::greater<double>>;
    using AskSide   = std::map<double, LevelMap>;

    // capacity  — expected peak live-order count; used to pre-reserve storage.
    explicit OptimizedOrderBook(std::size_t capacity = 1'000'000);

    // ── Mutators ──────────────────────────────────────────────────────────────

    void addOrder(const std::string& id, double price, int quantity, bool isBuy);
    void modifyOrder(const std::string& id, double newPrice, int newQuantity);
    void deleteOrder(const std::string& id);

    // ── Batch insertion with 2-wide loop unrolling ────────────────────────────

    struct OrderSpec {
        std::string id;
        double      price;
        int         quantity;
        bool        isBuy;
    };

    // Process a batch of orders.  The loop is manually unrolled 2× so the
    // CPU can overlap two independent instruction streams per iteration.
    void processOrderBatch(const std::vector<OrderSpec>& batch);

    // ── Matching ──────────────────────────────────────────────────────────────

    std::vector<Trade> matchOrder(const std::string& id, double price,
                                  int quantity, bool isBuy);

    // ── Accessors ─────────────────────────────────────────────────────────────

    std::optional<double> bestBid()    const;
    std::optional<double> bestAsk()    const;
    std::optional<double> spread()     const;

    bool        hasOrder(const std::string& id) const;
    std::size_t orderCount()  const noexcept { return pool_.liveCount(); }
    int         totalAdded()  const noexcept { return orderCounter_.load(std::memory_order_relaxed); }

    const BidSide& bids()     const noexcept { return bids_; }
    const AskSide& asks()     const noexcept { return asks_; }

    void printTop(int depth = 5) const;

private:
    BidSide bids_;
    AskSide asks_;

    // ID → pointer into the memory pool slab (stable, no rehash penalty).
    std::unordered_map<std::string, Order*, FNVHash> lookup_;

    // Pre-allocated slab — avoids per-order dynamic allocation.
    MemoryPool<Order> pool_;

    // Lock-free running total of orders ever submitted.
    std::atomic<int> orderCounter_{0};

    void insertIntoSide(Order* orderPtr);
    void removeFromSide(Order* orderPtr);
};
