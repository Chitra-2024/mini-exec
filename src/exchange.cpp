// Publishes market data over UDP multicast, "loses" about 1% on purpose,
// and resends lost packets over TCP when asked.
#include <chrono>
#include <functional>
#include <random>
#include <thread>
#include <vector>

#include "net.hpp"
#include "protocol.hpp"

constexpr uint64_t COUNT = 20000;

std::vector<Packet> make_packets() {
    std::mt19937 rng(42);
    auto roll = [&](int n) { return static_cast<int>(rng() % n); };
    std::vector<Packet> all;
    all.reserve(COUNT);
    uint64_t next_id = 1;
    for (uint64_t seq = 1; seq <= COUNT; ++seq) {
        Packet p{};
        p.seq = seq;
        if (roll(100) < 30 && next_id > 100) {
            p.type = Type::Cancel;
            p.id = next_id - 1 - roll(100);
        } else {
            p.type = Type::New;
            p.id = next_id++;
            p.is_buy = roll(2);
            p.price = p.is_buy ? 1001 - roll(11) : 999 + roll(11);
            p.qty = 1 + roll(100);
        }
        all.push_back(p);
    }
    return all;
}

// Runs on its own thread. It only READS the packets, so no lock is needed.
void serve_recovery(Socket client, const std::vector<Packet>& all) {
    Request r;
    while (recv_all(client, &r, sizeof(r))) {
        if (r.from < 1 || r.to > all.size() || r.from > r.to) break;   // bad request
        const int bytes = static_cast<int>((r.to - r.from + 1) * sizeof(Packet));
        if (!send_all(client, &all[r.from - 1], bytes)) break;
    }
}

int main() {
    net_start();
    const std::vector<Packet> all = make_packets();   // kept so we can resend

    Socket server = make_socket(SOCK_STREAM);
    set_option(server, SOL_SOCKET, SO_REUSEADDR, 1);
    sockaddr_in tcp = address("127.0.0.1", TCP_PORT);
    check(bind(server, reinterpret_cast<sockaddr*>(&tcp), sizeof(tcp)) == 0, "bind");
    check(listen(server, 1) == 0, "listen");

    Socket udp = make_socket(SOCK_DGRAM);
    const in_addr local = address("127.0.0.1", 0).sin_addr;
    set_option(udp, IPPROTO_IP, IP_MULTICAST_IF, local);   // stay on this computer
    sockaddr_in group = address(MCAST_IP, UDP_PORT);
    auto publish = [&](const Packet& p) {
        sendto(udp, reinterpret_cast<const char*>(&p), sizeof(p), 0,
               reinterpret_cast<sockaddr*>(&group), sizeof(group));
    };

    std::printf("Exchange waiting for the trader...\n");
    std::fflush(stdout);
    Socket client = accept(server, nullptr, nullptr);
    std::thread recovery(serve_recovery, client, std::cref(all));

    std::mt19937 loss(7);
    int dropped = 0;
    for (const Packet& p : all) {
        if (loss() % 100 == 0) ++dropped;              // pretend the network lost it
        else publish(p);
        const auto next = std::chrono::steady_clock::now() + std::chrono::microseconds(50);
        while (std::chrono::steady_clock::now() < next) {}
    }

    Packet end{};                                      // reveals losses at the very end
    end.seq = COUNT + 1;
    end.type = Type::End;
    for (int i = 0; i < 5; ++i) {
        publish(end);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    recovery.join();                                   // until the trader disconnects

    OrderBook book;
    int64_t volume = 0, bid = 0, ask = 0;
    for (const Packet& p : all) apply(book, p, volume);
    book.best_bid(bid);
    book.best_ask(ask);
    std::printf("Sent %d, dropped %d on purpose\n", static_cast<int>(COUNT) - dropped, dropped);
    std::printf("Correct book: bid %lld, ask %lld, traded volume %lld\n",
                static_cast<long long>(bid), static_cast<long long>(ask),
                static_cast<long long>(volume));
}