#include "OrderBook.hpp"

#include <iostream>
#include <iomanip>
#include <chrono>

// ─── Private helpers ──────────────────────────────────────────────────────────

void OrderBook::insertIntoSide(const Order& order) {
    if (order.isBuy) {
        auto& level = bids_[order.price];
        level[order.id] = order;
        lookup_[order.id] = &level[order.id];
    } else {
        auto& level = asks_[order.price];
        level[order.id] = order;
        lookup_[order.id] = &level[order.id];
    }
}

void OrderBook::removeFromSide(const Order& order) {
    if (order.isBuy) {
        auto it = bids_.find(order.price);
        if (it != bids_.end()) {
            it->second.erase(order.id);
            if (it->second.empty()) bids_.erase(it);
        }
    } else {
        auto it = asks_.find(order.price);
        if (it != asks_.end()) {
            it->second.erase(order.id);
            if (it->second.empty()) asks_.erase(it);
        }
    }
}

// ─── Public interface ─────────────────────────────────────────────────────────

void OrderBook::addOrder(const std::string& id, double price,
                         int quantity, bool isBuy) {
    // If ID already exists, replace it (idempotent upsert).
    if (lookup_.count(id)) deleteOrder(id);

    Order order(id, price, quantity, isBuy);
    insertIntoSide(order);
}

void OrderBook::modifyOrder(const std::string& id,
                            double newPrice, int newQuantity) {
    auto it = lookup_.find(id);
    if (it == lookup_.end()) return;

    const bool isBuy = it->second->isBuy;
    removeFromSide(*it->second);
    lookup_.erase(it);

    Order updated(id, newPrice, newQuantity, isBuy);
    insertIntoSide(updated);
}

void OrderBook::deleteOrder(const std::string& id) {
    auto it = lookup_.find(id);
    if (it == lookup_.end()) return;

    removeFromSide(*it->second);
    lookup_.erase(it);
}

std::vector<Trade> OrderBook::matchOrder(const std::string& id, double price,
                                         int quantity, bool isBuy) {
    std::vector<Trade> trades;
    auto arrival = std::chrono::steady_clock::now();

    if (isBuy) {
        // Aggressive buy: cross against the lowest asks.
        while (quantity > 0 && !asks_.empty()) {
            auto& [bestAskPrice, level] = *asks_.begin();
            if (bestAskPrice > price) break;  // no crossing

            auto levelIt = level.begin();
            while (quantity > 0 && levelIt != level.end()) {
                Order& resting = levelIt->second;
                int    filled  = std::min(quantity, resting.quantity);

                long long latency = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - arrival).count();

                trades.push_back({id, resting.id, bestAskPrice, filled, latency});

                quantity          -= filled;
                resting.quantity  -= filled;

                if (resting.quantity == 0) {
                    lookup_.erase(resting.id);
                    levelIt = level.erase(levelIt);
                } else {
                    ++levelIt;
                }
            }
            if (level.empty()) asks_.erase(asks_.begin());
        }
    } else {
        // Aggressive sell: cross against the highest bids.
        while (quantity > 0 && !bids_.empty()) {
            auto& [bestBidPrice, level] = *bids_.begin();
            if (bestBidPrice < price) break;

            auto levelIt = level.begin();
            while (quantity > 0 && levelIt != level.end()) {
                Order& resting = levelIt->second;
                int    filled  = std::min(quantity, resting.quantity);

                long long latency = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - arrival).count();

                trades.push_back({resting.id, id, bestBidPrice, filled, latency});

                quantity          -= filled;
                resting.quantity  -= filled;

                if (resting.quantity == 0) {
                    lookup_.erase(resting.id);
                    levelIt = level.erase(levelIt);
                } else {
                    ++levelIt;
                }
            }
            if (level.empty()) bids_.erase(bids_.begin());
        }
    }

    // Any remaining quantity rests in the book.
    if (quantity > 0) addOrder(id, price, quantity, isBuy);

    return trades;
}

std::optional<double> OrderBook::bestBid() const {
    if (bids_.empty()) return std::nullopt;
    return bids_.begin()->first;
}

std::optional<double> OrderBook::bestAsk() const {
    if (asks_.empty()) return std::nullopt;
    return asks_.begin()->first;
}

std::optional<double> OrderBook::spread() const {
    auto bid = bestBid();
    auto ask = bestAsk();
    if (!bid || !ask) return std::nullopt;
    return *ask - *bid;
}

bool OrderBook::hasOrder(const std::string& id) const {
    return lookup_.count(id) > 0;
}

void OrderBook::printTop(int depth) const {
    std::cout << "\n  ── Ask side ───────────────────────────────\n";
    int n = 0;
    for (auto it = asks_.rbegin(); it != asks_.rend() && n < depth; ++it, ++n) {
        int totalQty = 0;
        for (auto& [_, o] : it->second) totalQty += o.quantity;
        std::cout << "    ASK " << std::fixed << std::setprecision(2)
                  << std::setw(8) << it->first
                  << "  qty=" << totalQty
                  << "  orders=" << it->second.size() << '\n';
    }
    std::cout << "  ── Bid side ───────────────────────────────\n";
    n = 0;
    for (auto it = bids_.begin(); it != bids_.end() && n < depth; ++it, ++n) {
        int totalQty = 0;
        for (auto& [_, o] : it->second) totalQty += o.quantity;
        std::cout << "    BID " << std::fixed << std::setprecision(2)
                  << std::setw(8) << it->first
                  << "  qty=" << totalQty
                  << "  orders=" << it->second.size() << '\n';
    }
    if (auto s = spread())
        std::cout << "  Spread: " << std::fixed << std::setprecision(4) << *s << '\n';
    std::cout << '\n';
}
