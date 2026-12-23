#include <cstdio>
#include <cstdlib>

#include "order_book.hpp"
#include "risk.hpp"
#include "spsc_queue.hpp"
#include "twap.hpp"

#define CHECK(x) \
    do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

int main() {
    // Order book: price priority, time priority, partial fill, cancel.
    OrderBook book;
    int64_t traded = 0, last_price = 0, price = 0;
    auto record = [&](int64_t p, int64_t q) { traded += q; last_price = p; };

    book.submit({1, Side::Sell, 101, 10}, record);
    book.submit({2, Side::Sell, 100, 10}, record);
    book.submit({3, Side::Sell, 100, 10}, record);
    CHECK(book.best_ask(price) && price == 100);
    CHECK(!book.best_bid(price));

    book.submit({4, Side::Buy, 100, 15}, record);   // takes all of #2, half of #3
    CHECK(traded == 15 && last_price == 100);
    CHECK(!book.cancel(2));                         // #2 was filled first
    CHECK(book.cancel(3));                          // #3 still has 5 left
    CHECK(book.best_ask(price) && price == 101);

    book.submit({5, Side::Buy, 102, 25}, record);   // takes 10 at 101, rests 15 at 102
    CHECK(traded == 25 && last_price == 101);
    CHECK(book.best_bid(price) && price == 102);
    CHECK(!book.best_ask(price));

    // TWAP
    Twap twap(100, 4, 1000, 10);
    CHECK(twap.next_slice(999) == 0);               // too early
    CHECK(twap.next_slice(1000) == 25);
    twap.on_fill(10);                               // only partly filled
    CHECK(twap.next_slice(1005) == 0);
    CHECK(twap.next_slice(1010) == 30);             // 90 left over 3 slices

    // Risk
    const RiskLimits limits{100, 5, 200};
    CHECK(passes_risk(limits, 100, 50, 100, 0));
    CHECK(!passes_risk(limits, 100, 101, 100, 0));  // too big
    CHECK(!passes_risk(limits, 110, 50, 100, 0));   // price too far
    CHECK(!passes_risk(limits, 100, 50, 100, 180)); // position too large

    // Queue
    SpscQueue<int, 2> q;
    int v = 0;
    CHECK(!q.pop(v));
    CHECK(q.push(1) && q.push(2) && !q.push(3));
    CHECK(q.pop(v) && v == 1);
    CHECK(q.pop(v) && v == 2);

    std::printf("All tests passed\n");
}