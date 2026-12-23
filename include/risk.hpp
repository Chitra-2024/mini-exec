#pragma once
#include <cstdint>
#include <cstdlib>

// Checks done BEFORE an order is allowed out.
struct RiskLimits {
    int64_t max_order_qty;    // one order cannot be too big
    int64_t max_price_gap;    // price cannot be too far from the market
    int64_t max_position;     // we cannot hold too much
};

inline bool passes_risk(const RiskLimits& limits, int64_t price, int64_t qty,
                        int64_t market_price, int64_t position) {
    if (qty <= 0 || qty > limits.max_order_qty) return false;
    if (std::llabs(price - market_price) > limits.max_price_gap) return false;
    if (position + qty > limits.max_position) return false;
    return true;
}