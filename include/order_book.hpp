#pragma once
#include <algorithm>
#include <cstdint>
#include <functional>
#include <iterator>
#include <list>
#include <map>
#include <unordered_map>

enum class Side { Buy, Sell };

struct Order {
    uint64_t id;
    Side     side;
    int64_t  price;   // in ticks (integer, never double)
    int64_t  qty;
};

// A price-time priority limit order book.
class OrderBook {
public:
    // Match the order against the other side, then rest whatever is left.
    // on_trade(price, qty) is called once for every trade.
    template <class OnTrade>
    void submit(Order o, OnTrade on_trade) {
        if (o.side == Side::Buy) match(asks_, o, on_trade);
        else                     match(bids_, o, on_trade);

        if (o.qty > 0) rest(o);
    }

    bool cancel(uint64_t id) {
        auto found = index_.find(id);
        if (found == index_.end()) return false;   // unknown, filled or already cancelled
        const Location loc = found->second;
        if (loc.side == Side::Buy) erase(bids_, loc);
        else                       erase(asks_, loc);
        index_.erase(found);
        return true;
    }

    // Both return false if that side of the book is empty.
    bool best_bid(int64_t& price) const {
        if (bids_.empty()) return false;
        price = bids_.begin()->first;
        return true;
    }
    bool best_ask(int64_t& price) const {
        if (asks_.empty()) return false;
        price = asks_.begin()->first;
        return true;
    }

private:
    using Level = std::list<Order>;          // oldest order at the front (FIFO)

    struct Location {
        Side            side;
        int64_t         price;
        Level::iterator it;
    };

    std::map<int64_t, Level, std::greater<int64_t>> bids_;   // highest price first
    std::map<int64_t, Level>                        asks_;   // lowest price first
    std::unordered_map<uint64_t, Location>          index_;  // order id -> where it is

    template <class Levels, class OnTrade>
    void match(Levels& opposite, Order& o, OnTrade& on_trade) {
        while (o.qty > 0 && !opposite.empty()) {
            auto best = opposite.begin();
            const int64_t price = best->first;

            // Stop if the best price is worse than our limit.
            if (o.side == Side::Buy  && price > o.price) break;
            if (o.side == Side::Sell && price < o.price) break;

            Level& level = best->second;
            Order& resting = level.front();
            const int64_t traded = std::min(o.qty, resting.qty);
            o.qty       -= traded;
            resting.qty -= traded;
            on_trade(price, traded);         // trade happens at the resting price

            if (resting.qty == 0) {
                index_.erase(resting.id);
                level.pop_front();
                if (level.empty()) opposite.erase(best);
            }
        }
    }

    void rest(const Order& o) {
        Level& level = (o.side == Side::Buy) ? bids_[o.price] : asks_[o.price];
        level.push_back(o);
        index_[o.id] = Location{o.side, o.price, std::prev(level.end())};
    }

    template <class Levels>
    void erase(Levels& levels, const Location& loc) {
        auto level = levels.find(loc.price);
        level->second.erase(loc.it);
        if (level->second.empty()) levels.erase(level);
    }
};