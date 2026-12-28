#pragma once
#include <cstdint>
#include "order_book.hpp"

enum class Type : uint32_t { New, Cancel, End };

// One message on the wire. Fixed-size fields only, so the bytes can be sent as they are.
struct Packet {
    uint64_t seq;       // 1, 2, 3, ... a jump means something was lost
    uint64_t id;        // order id (new or to be cancelled)
    int64_t  price;
    int64_t  qty;
    Type     type;
    uint32_t is_buy;
};

struct Request {        // "please resend packets from..to"
    uint64_t from, to;
};

// Both programs use this, so their books are built the same way.
inline void apply(OrderBook& book, const Packet& p, int64_t& volume) {
    if (p.type == Type::Cancel) {
        book.cancel(p.id);
    } else if (p.type == Type::New) {
        const Side side = p.is_buy ? Side::Buy : Side::Sell;
        book.submit({p.id, side, p.price, p.qty},
                    [&](int64_t, int64_t q) { volume += q; });
    }
}