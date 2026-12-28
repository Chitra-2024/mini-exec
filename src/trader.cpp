// Receives multicast market data, detects gaps, recovers over TCP, builds the book.
// Run with --no-recovery to see what goes wrong without it.
#include <cstring>
#include <vector>

#include "net.hpp"
#include "protocol.hpp"

int main(int argc, char** argv) {
    const bool recover = !(argc > 1 && std::strcmp(argv[1], "--no-recovery") == 0);
    net_start();

    // 1. Join the multicast group first, so nothing is missed.
    Socket udp = make_socket(SOCK_DGRAM);
    set_option(udp, SOL_SOCKET, SO_REUSEADDR, 1);
    set_option(udp, SOL_SOCKET, SO_RCVBUF, 4 * 1024 * 1024);
    sockaddr_in any = address("0.0.0.0", UDP_PORT);
    check(bind(udp, reinterpret_cast<sockaddr*>(&any), sizeof(any)) == 0, "bind");
    ip_mreq join{};
    join.imr_multiaddr = address(MCAST_IP, 0).sin_addr;
    join.imr_interface = address("127.0.0.1", 0).sin_addr;
    set_option(udp, IPPROTO_IP, IP_ADD_MEMBERSHIP, join);
    set_receive_timeout(udp, 5);

    // 2. Connect for recovery. This also tells the exchange to start.
    Socket tcp = make_socket(SOCK_STREAM);
    sockaddr_in server = address("127.0.0.1", TCP_PORT);
    check(connect(tcp, reinterpret_cast<sockaddr*>(&server), sizeof(server)) == 0,
          "connect (start the exchange first)");

    OrderBook book;
    int64_t volume = 0;
    uint64_t expected = 1;              // the sequence number we want next
    int gaps = 0, missed = 0;

    while (true) {
        Packet p;
        const int n = recv(udp, reinterpret_cast<char*>(&p), sizeof(p), 0);
        check(n == static_cast<int>(sizeof(p)), "no market data received");

        if (p.seq < expected) continue;              // old or duplicate

        if (p.seq > expected) {                      // gap: packets were lost
            ++gaps;
            const Request r{expected, p.seq - 1};
            const int count = static_cast<int>(r.to - r.from + 1);
            missed += count;
            if (recover) {
                std::vector<Packet> resent(count);
                check(send_all(tcp, &r, sizeof(r)), "request");
                check(recv_all(tcp, resent.data(), count * static_cast<int>(sizeof(Packet))),
                      "recovery");
                for (const Packet& old : resent) apply(book, old, volume);  // in order
            }
        }

        if (p.type == Type::End) break;
        apply(book, p, volume);
        expected = p.seq + 1;
    }

    int64_t bid = 0, ask = 0;
    book.best_bid(bid);
    book.best_ask(ask);
    std::printf("Gaps found: %d, packets missed: %d, recovery %s\n",
                gaps, missed, recover ? "ON" : "OFF");
    std::printf("My book:      bid %lld, ask %lld, traded volume %lld\n",
                static_cast<long long>(bid), static_cast<long long>(ask),
                static_cast<long long>(volume));
}