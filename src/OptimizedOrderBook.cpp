#include "OptimizedOrderBook.hpp"

#include <iostream>
#include <iomanip>
#include <chrono>
#include <cassert>

// ─── Construction ─────────────────────────────────────────────────────────────

OptimizedOrderBook::OptimizedOrderBook(std::size_t capacity)
    : pool_(capacity)
{
    // Pre-reserve the lookup table to avoid runtime rehashing.
    lookup_.reserve(capacity);
}

// ─── Private helpers ──────────────────────────────────────────────────────────

void OptimizedOrderBook::insertIntoSide(Order* p) {
    if (p->isBuy) {
        bids_[p->price][p->id] = p;
    } else {
        asks_[p->price][p->id] = p;
    }
    lookup_[p->id] = p;
}

void OptimizedOrderBook::removeFromSide(Order* p) {
    if (p->isBuy) {
        auto it = bids_.find(p->price);
        if (it != bids_.end()) {
            it->second.erase(p->id);
            if (it->second.empty()) bids_.erase(it);
        }
    } else {
        auto it = asks_.find(p->price);
        if (it != asks_.end()) {
            it->second.erase(p->id);
            if (it->second.empty()) asks_.erase(it);
        }
    }
}

// ─── Mutators ─────────────────────────────────────────────────────────────────

void OptimizedOrderBook::addOrder(const std::string& id, double price,
                                  int quantity, bool isBuy) {
    // Branch hinted: the common case is a new order, not a replacement.
    if (lookup_.count(id)) [[unlikely]] { deleteOrder(id); }

    Order* p = pool_.emplace(id, price, quantity, isBuy);
    insertIntoSide(p);

    // Lock-free increment — no mutex, no cache-line contention.
    orderCounter_.fetch_add(1, std::memory_order_relaxed);
}

void OptimizedOrderBook::modifyOrder(const std::string& id,
                                     double newPrice, int newQuantity) {
    auto it = lookup_.find(id);
    if (it == lookup_.end()) [[unlikely]] { return; }

    Order* p = it->second;
    removeFromSide(p);
    lookup_.erase(it);
    pool_.release(p);

    Order* updated = pool_.emplace(id, newPrice, newQuantity, p->isBuy);
    insertIntoSide(updated);
}

void OptimizedOrderBook::deleteOrder(const std::string& id) {
    auto it = lookup_.find(id);
    if (it == lookup_.end()) [[unlikely]] { return; }

    Order* p = it->second;
    removeFromSide(p);
    pool_.release(p);
    lookup_.erase(it);
}

// ─── Batch processing (2-wide unrolled loop) ──────────────────────────────────

void OptimizedOrderBook::processOrderBatch(const std::vector<OrderSpec>& batch) {
    const std::size_t n = batch.size();
    std::size_t i = 0;

    // Process pairs of orders per iteration — two independent call sequences
    // let the out-of-order core overlap their execution.
    for (; i + 1 < n; i += 2) {
        addOrder(batch[i].id,     batch[i].price,     batch[i].quantity,     batch[i].isBuy);
        addOrder(batch[i+1].id,   batch[i+1].price,   batch[i+1].quantity,   batch[i+1].isBuy);
    }
    // Scalar tail for odd-length batches.
    if (i < n) {
        addOrder(batch[i].id, batch[i].price, batch[i].quantity, batch[i].isBuy);
    }
}

// ─── Matching ─────────────────────────────────────────────────────────────────

std::vector<Trade> OptimizedOrderBook::matchOrder(const std::string& id, double price,
                                                  int quantity, bool isBuy) {
    std::vector<Trade> trades;
    auto arrival = std::chrono::steady_clock::now();

    if (isBuy) {
        while (quantity > 0 && !asks_.empty()) {
            auto& [bestAskPrice, level] = *asks_.begin();
            if (bestAskPrice > price) break;

            auto levelIt = level.begin();
            while (quantity > 0 && levelIt != level.end()) {
                Order* resting = levelIt->second;
                int    filled  = std::min(quantity, resting->quantity);

                long long latency = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - arrival).count();

                trades.push_back({id, resting->id, bestAskPrice, filled, latency});

                quantity           -= filled;
                resting->quantity  -= filled;

                if (resting->quantity == 0) {
                    lookup_.erase(resting->id);
                    pool_.release(resting);
                    levelIt = level.erase(levelIt);
                } else {
                    ++levelIt;
                }
            }
            if (level.empty()) asks_.erase(asks_.begin());
        }
    } else {
        while (quantity > 0 && !bids_.empty()) {
            auto& [bestBidPrice, level] = *bids_.begin();
            if (bestBidPrice < price) break;

            auto levelIt = level.begin();
            while (quantity > 0 && levelIt != level.end()) {
                Order* resting = levelIt->second;
                int    filled  = std::min(quantity, resting->quantity);

                long long latency = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - arrival).count();

                trades.push_back({resting->id, id, bestBidPrice, filled, latency});

                quantity           -= filled;
                resting->quantity  -= filled;

                if (resting->quantity == 0) {
                    lookup_.erase(resting->id);
                    pool_.release(resting);
                    levelIt = level.erase(levelIt);
                } else {
                    ++levelIt;
                }
            }
            if (level.empty()) bids_.erase(bids_.begin());
        }
    }

    if (quantity > 0) addOrder(id, price, quantity, isBuy);

    return trades;
}

// ─── Accessors ────────────────────────────────────────────────────────────────

std::optional<double> OptimizedOrderBook::bestBid() const {
    if (bids_.empty()) return std::nullopt;
    return bids_.begin()->first;
}

std::optional<double> OptimizedOrderBook::bestAsk() const {
    if (asks_.empty()) return std::nullopt;
    return asks_.begin()->first;
}

std::optional<double> OptimizedOrderBook::spread() const {
    auto bid = bestBid();
    auto ask = bestAsk();
    if (!bid || !ask) return std::nullopt;
    return *ask - *bid;
}

bool OptimizedOrderBook::hasOrder(const std::string& id) const {
    return lookup_.count(id) > 0;
}

void OptimizedOrderBook::printTop(int depth) const {
    std::cout << "\n  ── Ask side (optimized) ───────────────────\n";
    int n = 0;
    for (auto it = asks_.rbegin(); it != asks_.rend() && n < depth; ++it, ++n) {
        int totalQty = 0;
        for (auto& [_, p] : it->second) totalQty += p->quantity;
        std::cout << "    ASK " << std::fixed << std::setprecision(2)
                  << std::setw(8) << it->first
                  << "  qty=" << totalQty
                  << "  orders=" << it->second.size() << '\n';
    }
    std::cout << "  ── Bid side (optimized) ───────────────────\n";
    n = 0;
    for (auto it = bids_.begin(); it != bids_.end() && n < depth; ++it, ++n) {
        int totalQty = 0;
        for (auto& [_, p] : it->second) totalQty += p->quantity;
        std::cout << "    BID " << std::fixed << std::setprecision(2)
                  << std::setw(8) << it->first
                  << "  qty=" << totalQty
                  << "  orders=" << it->second.size() << '\n';
    }
    if (auto s = spread())
        std::cout << "  Spread: " << std::fixed << std::setprecision(4) << *s << '\n';
    std::cout << '\n';
}
