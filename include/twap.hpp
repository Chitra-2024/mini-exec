#pragma once
#include <cstdint>

// TWAP: split a big order into equal slices, sent at equal time intervals.
class Twap {
public:
    Twap(int64_t total_qty, int slices, int64_t start_ns, int64_t interval_ns)
        : total_(total_qty), slices_(slices), next_time_(start_ns), interval_(interval_ns) {}

    // Returns the quantity to send now, or 0 if it is not time yet.
    // Anything that did not fill earlier is spread over the remaining slices.
    int64_t next_slice(int64_t now_ns) {
        if (sent_ >= slices_ || now_ns < next_time_) return 0;
        const int64_t slices_left = slices_ - sent_;
        const int64_t remaining   = total_ - filled_;
        ++sent_;
        next_time_ += interval_;
        return (remaining + slices_left - 1) / slices_left;   // divide, rounding up
    }

    bool    done() const         { return sent_ >= slices_; }
    void    on_fill(int64_t qty) { filled_ += qty; }
    int64_t filled() const       { return filled_; }

private:
    int64_t total_;
    int     slices_;
    int64_t next_time_;
    int64_t interval_;
    int     sent_   = 0;
    int64_t filled_ = 0;
};