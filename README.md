# Mini Execution Engine (C++17)

A small simulator: random market orders go through a lock-free queue into a limit order
book, and a TWAP algorithm buys a large order in slices, with risk checks before each one.

## Build and run
    g++ -std=c++17 -O2 -pthread -Iinclude tests/tests.cpp -o tests_run
    g++ -std=c++17 -O2 -pthread -Iinclude src/main.cpp -o mini_exec
    ./tests_run
    ./mini_exec

## Design
- Integer tick prices, so comparisons are exact.
- Price-time priority: a sorted map of levels, a FIFO list per level.
- Single-producer single-consumer queue: no locks.
- The book is owned by one thread, so it needs no lock.
- Two separate demos: the TWAP engine runs in one process; exchange and trader
  show UDP multicast with TCP recovery on one machine.
- Latency is measured from the scheduled send time, so delays are not hidden.

## Limitations
- The book allocates memory on each new order. A preallocated pool would fix this.
- Synthetic orders, and our own orders match directly against the simulated book.