#pragma once
// Small wrapper so the same code works on Windows and Linux.
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
  #include <winsock2.h>
  #include <ws2tcpip.h>
  using Socket = SOCKET;
#else
  #include <arpa/inet.h>
  #include <netinet/in.h>
  #include <sys/socket.h>
  #include <sys/time.h>
  #include <unistd.h>
  using Socket = int;
#endif

constexpr const char* MCAST_IP    = "239.1.1.1";   // multicast group address
constexpr int         UDP_PORT = 30001;         // market data
constexpr int         TCP_PORT = 30002;         // recovery requests

inline void check(bool ok, const char* what) {
    if (!ok) { std::printf("Network error: %s\n", what); std::exit(1); }
}

inline void net_start() {                       // Windows needs this once
#ifdef _WIN32
    WSADATA data;
    check(WSAStartup(MAKEWORD(2, 2), &data) == 0, "WSAStartup");
#endif
}

inline Socket make_socket(int type) {
    Socket s = socket(AF_INET, type, 0);
#ifdef _WIN32
    check(s != INVALID_SOCKET, "socket");
#else
    check(s >= 0, "socket");
#endif
    return s;
}

inline sockaddr_in address(const char* ip, int port) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<unsigned short>(port));
    a.sin_addr.s_addr = inet_addr(ip);
    return a;
}

template <class T>
void set_option(Socket s, int level, int name, const T& value) {
    check(setsockopt(s, level, name, reinterpret_cast<const char*>(&value),
                     sizeof(value)) == 0, "setsockopt");
}

inline void set_receive_timeout(Socket s, int seconds) {
#ifdef _WIN32
    const DWORD t = seconds * 1000;
#else
    const timeval t{seconds, 0};
#endif
    set_option(s, SOL_SOCKET, SO_RCVTIMEO, t);
}

// TCP is a stream of bytes, so keep going until the whole message has moved.
inline bool send_all(Socket s, const void* data, int size) {
    const char* p = static_cast<const char*>(data);
    while (size > 0) {
        const int n = send(s, p, size, 0);
        if (n <= 0) return false;
        p += n;
        size -= n;
    }
    return true;
}

inline bool recv_all(Socket s, void* data, int size) {
    char* p = static_cast<char*>(data);
    while (size > 0) {
        const int n = recv(s, p, size, 0);
        if (n <= 0) return false;              // closed or error
        p += n;
        size -= n;
    }
    return true;
}