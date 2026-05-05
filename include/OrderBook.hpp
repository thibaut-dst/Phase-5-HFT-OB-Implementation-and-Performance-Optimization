#pragma once

#include <map>
#include <unordered_map>
#include <string>
#include <vector>
#include <functional>
#include <optional>

#include "Order.hpp"

// ─── Basic HFT Order Book ─────────────────────────────────────────────────────
//
// Data layout (as specified by the assignment):
//   bids  : std::map<price, unordered_map<id, Order>, descending>
//   asks  : std::map<price, unordered_map<id, Order>, ascending>
//   lookup: std::unordered_map<id, Order*>  — O(1) order retrieval
//
// All three operations (add / modify / delete) are O(log P + 1)
// where P is the number of distinct price levels.

class OrderBook {
public:
    // ── Price-level map types ─────────────────────────────────────────────────
    using LevelMap = std::unordered_map<std::string, Order>;

    // Bids: highest price first (best bid at begin())
    using BidSide  = std::map<double, LevelMap, std::greater<double>>;
    // Asks: lowest price first  (best ask at begin())
    using AskSide  = std::map<double, LevelMap>;

    OrderBook() = default;

    // ── Mutators ──────────────────────────────────────────────────────────────

    // Insert a new order.  Duplicate IDs replace the existing order.
    void addOrder(const std::string& id, double price, int quantity, bool isBuy);

    // Relocate an existing order to a new price/quantity.
    // No-op if 'id' is not found.
    void modifyOrder(const std::string& id, double newPrice, int newQuantity);

    // Remove an order by ID.  No-op if 'id' is not found.
    void deleteOrder(const std::string& id);

    // ── Matching ──────────────────────────────────────────────────────────────

    // After inserting an aggressive order, cross it against the opposite side.
    // Returns the list of trades produced.  Partial fills leave a residual order.
    std::vector<Trade> matchOrder(const std::string& id, double price,
                                  int quantity, bool isBuy);

    // ── Accessors ─────────────────────────────────────────────────────────────

    std::optional<double> bestBid() const;
    std::optional<double> bestAsk() const;
    std::optional<double> spread()  const;

    bool        hasOrder(const std::string& id) const;
    std::size_t orderCount()  const noexcept { return lookup_.size(); }
    std::size_t bidLevels()   const noexcept { return bids_.size(); }
    std::size_t askLevels()   const noexcept { return asks_.size(); }

    const BidSide& bids() const noexcept { return bids_; }
    const AskSide& asks() const noexcept { return asks_; }

    void printTop(int depth = 5) const;

protected:
    BidSide bids_;
    AskSide asks_;

    // Fast O(1) ID → Order* lookup (pointer into the map node — stable).
    std::unordered_map<std::string, Order*> lookup_;

private:
    // Insert into the appropriate side + lookup table.
    void insertIntoSide(const Order& order);

    // Remove from side only (does NOT touch lookup_).
    void removeFromSide(const Order& order);
};
