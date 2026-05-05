#pragma once

#include <string>
#include <chrono>

// A single resting order on one side of the book.
struct Order {
    std::string id;
    double      price;
    int         quantity;
    bool        isBuy;
    std::chrono::steady_clock::time_point timestamp;

    Order() = default;

    Order(std::string id_, double price_, int quantity_, bool isBuy_)
        : id(std::move(id_))
        , price(price_)
        , quantity(quantity_)
        , isBuy(isBuy_)
        , timestamp(std::chrono::steady_clock::now())
    {}
};

// Result of a price-crossing match between two resting orders.
struct Trade {
    std::string buyOrderId;
    std::string sellOrderId;
    double      price;
    int         quantity;
    long long   latencyNs;  // wall-clock ns from order arrival to trade
};
