// Thread 1 (market) creates random orders and pushes them into a lock-free queue.
// Thread 2 (engine) updates the order book, runs TWAP and checks risk.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <random>
#include <thread>
#include <vector>

#include "order_book.hpp"
#include "risk.hpp"
#include "spsc_queue.hpp"
#include "twap.hpp"

struct Message {
    Order    order;       // a new order
    uint64_t cancel_id;   // if not 0, cancel this order instead
    int64_t  send_ns;     // when it was supposed to be sent
};

// What happened on one TWAP slice. Saved now, printed later.
struct Slice {
    int64_t wanted, filled, bid, ask;
    bool    rejected;
};

constexpr int     NUM_MESSAGES = 200000;
constexpr int64_t GAP_NS       = 10000;   // one message every 10 microseconds

int64_t now_ns() {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}

void market_thread(SpscQueue<Message, 1024>& queue, int64_t start_ns) {
    std::mt19937 rng(42);                             // fixed seed: same orders every run
    std::uniform_int_distribution<int> percent(0, 99);
    std::uniform_int_distribution<int> offset(0, 10);
    std::uniform_int_distribution<int> quantity(1, 100);
    uint64_t next_id = 1;

    for (int i = 0; i < NUM_MESSAGES; ++i) {
        Message m{};
        m.send_ns = start_ns + i * GAP_NS;

        if (percent(rng) < 30 && next_id > 100) {     // 30%: cancel a recent order
            m.cancel_id = next_id - 1 - percent(rng);
        } else {                                      // 70%: new order around price 1000
            const Side side = (percent(rng) < 50) ? Side::Buy : Side::Sell;
            const int64_t price = (side == Side::Buy) ? 1001 - offset(rng)
                                                      :  999 + offset(rng);
            m.order = Order{next_id++, side, price, quantity(rng)};
        }

        while (now_ns() < m.send_ns) {}               // wait for our time slot
        while (!queue.push(m)) {}                     // wait if the queue is full
    }
}

int main() {
    static SpscQueue<Message, 1024> queue;
    OrderBook book;

    const int64_t start_ns = now_ns() + 10'000'000;   // start in 10 ms

    // Buy 2000 in 10 slices, one every 150 ms, beginning after 200 ms.
    constexpr int64_t PARENT_QTY = 2000;
    const int64_t twap_start = start_ns + 200'000'000;
    Twap twap(PARENT_QTY, 10, twap_start, 150'000'000);
    const RiskLimits limits{1000, 20, PARENT_QTY};

    std::vector<int64_t> latencies;
    latencies.reserve(NUM_MESSAGES);                  // allocate once, up front
    std::vector<Slice> slices;
    slices.reserve(10);

    int64_t cost = 0;                                 // sum of price * qty we paid
    int64_t market_value = 0, market_qty = 0;         // other people's trades, for VWAP
    uint64_t my_id = 1'000'000'000;                   // our ids never clash with market ids

    std::thread market(market_thread, std::ref(queue), start_ns);

    for (int received = 0; received < NUM_MESSAGES; ++received) {
        Message m;
        while (!queue.pop(m)) {}                      // busy-wait: never sleep

        // 1. Update the book.
        const bool trading = m.send_ns >= twap_start && !twap.done();
        if (m.cancel_id != 0) {
            book.cancel(m.cancel_id);
        } else {
            book.submit(m.order, [&](int64_t p, int64_t q) {
                if (trading) { market_value += p * q; market_qty += q; }
            });
        }

        latencies.push_back(now_ns() - m.send_ns);

        // 2. Ask TWAP whether it is time to trade.
        const int64_t qty = twap.next_slice(m.send_ns);
        if (qty == 0) continue;

        int64_t bid = 0, ask = 0;
        if (!book.best_bid(bid) || !book.best_ask(ask)) continue;

        // 3. Risk check, then send.
        const int64_t price = ask + 2;                // willing to pay up to 2 ticks more
        if (!passes_risk(limits, price, qty, (bid + ask) / 2, twap.filled())) {
            slices.push_back({qty, 0, bid, ask, true});
            continue;
        }

        const uint64_t id = my_id++;
        int64_t filled_now = 0;
        book.submit(Order{id, Side::Buy, price, qty}, [&](int64_t p, int64_t q) {
            twap.on_fill(q);
            cost += p * q;
            filled_now += q;
        });
        book.cancel(id);                              // do not leave the rest in the book

        slices.push_back({qty, filled_now, bid, ask, false});
    }
    market.join();

    // All printing happens after the loop: printing is slow.
    for (const Slice& s : slices) {
        std::printf("Slice: wanted %lld, filled %lld, bid %lld, ask %lld%s\n",
                    static_cast<long long>(s.wanted), static_cast<long long>(s.filled),
                    static_cast<long long>(s.bid), static_cast<long long>(s.ask),
                    s.rejected ? "  (rejected by risk)" : "");
    }

    std::printf("\nFilled %lld of %lld\n", static_cast<long long>(twap.filled()),
                static_cast<long long>(PARENT_QTY));
    if (twap.filled() > 0) {
        std::printf("Average price: %.2f\n",
                    static_cast<double>(cost) / static_cast<double>(twap.filled()));
    }

    if (market_qty > 0) {
        std::printf("Market VWAP:   %.2f\n",
                    static_cast<double>(market_value) / static_cast<double>(market_qty));
    }

    std::sort(latencies.begin(), latencies.end());
    std::printf("Latency (scheduled send -> book updated), nanoseconds\n");
    std::printf("  p50 %lld   p99 %lld   max %lld\n",
                static_cast<long long>(latencies[latencies.size() / 2]),
                static_cast<long long>(latencies[latencies.size() * 99 / 100]),
                static_cast<long long>(latencies.back()));
}