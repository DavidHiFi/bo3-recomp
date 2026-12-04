// BSD sockets for net.cpp / rendezvous.cpp / dw_server.cpp on every host.
//
// POSIX: the system headers plus thin helpers (socketpair, fcntl, sendmsg / recvmsg...).
// Windows: the slice of the BSD API those files use, declared by hand over ws2_32 - <winsock2.h> pulls in <windows.h>, whose
// macros clash with guest.h (STATUS_* / ERROR_*), the reason hostos.h exists. The real ws2_32 entry points are declared under
// other names with an assembler label; the POSIX-looking wrappers below call them. socketpair() is emulated with a pair of
// connected loopback sockets (UDP for datagram pairs - one datagram per send - and TCP for streams).
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <sys/types.h>

#ifndef _WIN32
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

inline int HostSocketPair(bool stream, int sv[2]) { return socketpair(AF_UNIX, (stream ? SOCK_STREAM : SOCK_DGRAM) | SOCK_CLOEXEC, 0, sv); }
inline void HostClose(int fd) { close(fd); }
inline bool HostGetNonblock(int fd) { return (fcntl(fd, F_GETFL) & O_NONBLOCK) != 0; }
inline void HostSetNonblock(int fd, bool on)
{
    int fl = fcntl(fd, F_GETFL);
    fcntl(fd, F_SETFL, on ? fl | O_NONBLOCK : fl & ~O_NONBLOCK);
}
inline int HostAvail(int fd) { int n = 0; ioctl(fd, FIONREAD, &n); return n; }
// one datagram made of two pieces (a header + the payload) / the same received into two buffers
inline ssize_t HostSend2(int fd, const void* a, size_t al, const void* b, size_t bl)
{
    iovec iov[2] = { { const_cast<void*>(a), al }, { const_cast<void*>(b), bl } };
    msghdr m{};
    m.msg_iov = iov;
    m.msg_iovlen = 2;
    return sendmsg(fd, &m, MSG_DONTWAIT | MSG_NOSIGNAL);   // full receive queue: dropped, like UDP
}
inline ssize_t HostRecv2(int fd, void* a, size_t al, void* b, size_t bl)
{
    iovec iov[2] = { { a, al }, { b, bl } };
    msghdr m{};
    m.msg_iov = iov;
    m.msg_iovlen = 2;
    return recvmsg(fd, &m, 0);
}
inline ssize_t HostRead(int fd, void* b, size_t n) { return read(fd, b, n); }
inline ssize_t HostWrite(int fd, const void* b, size_t n) { return write(fd, b, n); }
inline int HostNetErrno() { return errno; }
inline void HostSetNetErrno(int e) { errno = e; }
inline void HostThreadName(const char* n) { pthread_setname_np(pthread_self(), n); }

#else   // ------------------------------------------------------------------------------------------- Windows
#include <mutex>
#include <unordered_map>
#include <vector>

typedef int socklen_t;
struct in_addr { uint32_t s_addr; };
struct sockaddr { unsigned short sa_family; char sa_data[14]; };
struct sockaddr_in { short sin_family; unsigned short sin_port; in_addr sin_addr; char sin_zero[8]; };
struct addrinfo   // (Windows field order)
{
    int ai_flags, ai_family, ai_socktype, ai_protocol;
    size_t ai_addrlen;
    char* ai_canonname;
    sockaddr* ai_addr;
    addrinfo* ai_next;
};
struct pollfd { int fd; short events; short revents; };
enum
{
    AF_UNIX = 1, AF_INET = 2, SOCK_STREAM = 1, SOCK_DGRAM = 2, SOCK_CLOEXEC = 0, SOL_SOCKET = 0xFFFF,
    SO_REUSEADDR = 4, SO_BROADCAST = 0x20, SO_SNDBUF = 0x1001, SO_RCVBUF = 0x1002,
    POLLIN = 0x300, POLLPRI = 0x400, POLLOUT = 0x10,
};
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
#ifndef MSG_DONTWAIT
#define MSG_DONTWAIT 0
#endif
constexpr uint32_t INADDR_ANY = 0, INADDR_LOOPBACK = 0x7F000001u, INADDR_BROADCAST = 0xFFFFFFFFu;

inline uint16_t htons(uint16_t v) { return __builtin_bswap16(v); }
inline uint16_t ntohs(uint16_t v) { return __builtin_bswap16(v); }
inline uint32_t htonl(uint32_t v) { return __builtin_bswap32(v); }
inline uint32_t ntohl(uint32_t v) { return __builtin_bswap32(v); }

extern "C"
{
struct w32_pollfd { uintptr_t fd; short events; short revents; };
uintptr_t w32_socket(int, int, int) __asm__("socket");
int w32_closesocket(uintptr_t) __asm__("closesocket");
int w32_ioctlsocket(uintptr_t, long, unsigned long*) __asm__("ioctlsocket");
int w32_bind(uintptr_t, const void*, int) __asm__("bind");
int w32_connect(uintptr_t, const void*, int) __asm__("connect");
int w32_listen(uintptr_t, int) __asm__("listen");
uintptr_t w32_accept(uintptr_t, void*, int*) __asm__("accept");
int w32_getsockname(uintptr_t, void*, int*) __asm__("getsockname");
int w32_setsockopt(uintptr_t, int, int, const char*, int) __asm__("setsockopt");
int w32_shutdown(uintptr_t, int) __asm__("shutdown");
int w32_send(uintptr_t, const char*, int, int) __asm__("send");
int w32_recv(uintptr_t, char*, int, int) __asm__("recv");
int w32_sendto(uintptr_t, const char*, int, int, const void*, int) __asm__("sendto");
int w32_recvfrom(uintptr_t, char*, int, int, void*, int*) __asm__("recvfrom");
int w32_WSAStartup(uint16_t, void*) __asm__("WSAStartup");
int w32_WSAGetLastError() __asm__("WSAGetLastError");
void w32_WSASetLastError(int) __asm__("WSASetLastError");
int w32_WSAPoll(w32_pollfd*, unsigned long, int) __asm__("WSAPoll");
int w32_WSAIoctl(uintptr_t, unsigned long, void*, unsigned long, void*, unsigned long, unsigned long*, void*, void*) __asm__("WSAIoctl");
int w32_getaddrinfo(const char*, const char*, const void*, addrinfo**) __asm__("getaddrinfo");
void w32_freeaddrinfo(addrinfo*) __asm__("freeaddrinfo");
void w32_Sleep(unsigned long) __asm__("Sleep");
}

inline void HostNetEnsure()
{
    static const bool once = [] {
        char wsadata[512];
        w32_WSAStartup(0x0202, wsadata);
        return true;
    }();
    (void)once;
}
inline uintptr_t HostSock(int fd) { return fd < 0 ? ~uintptr_t(0) : uintptr_t(unsigned(fd)); }

inline int socket(int af, int type, int proto)
{
    HostNetEnsure();
    uintptr_t s = w32_socket(af, type & 0xF, proto);
    if (s == ~uintptr_t(0)) return -1;
    if ((type & 0xF) == SOCK_DGRAM)
    {
        // a datagram to a closed port must not make later receives fail with WSAECONNRESET (SIO_UDP_CONNRESET off)
        unsigned long off = 0, got = 0;
        w32_WSAIoctl(s, 0x9800000Cul, &off, sizeof(off), nullptr, 0, &got, nullptr, nullptr);
    }
    return int(s);
}
inline void HostClose(int fd) { w32_closesocket(HostSock(fd)); }
inline int bind(int fd, const sockaddr* a, int l) { return w32_bind(HostSock(fd), a, l); }
inline int connect(int fd, const sockaddr* a, int l) { return w32_connect(HostSock(fd), a, l); }
inline int getsockname(int fd, sockaddr* a, socklen_t* l) { return w32_getsockname(HostSock(fd), a, l); }
inline int shutdown(int fd, int how) { return w32_shutdown(HostSock(fd), how); }
template <class T> inline int setsockopt(int fd, int level, int opt, const T* v, int l) { return w32_setsockopt(HostSock(fd), level, opt, reinterpret_cast<const char*>(v), l); }
inline ssize_t send(int fd, const void* b, size_t n, int f) { return w32_send(HostSock(fd), static_cast<const char*>(b), int(n), f); }
inline ssize_t recv(int fd, void* b, size_t n, int f) { return w32_recv(HostSock(fd), static_cast<char*>(b), int(n), f); }
inline ssize_t sendto(int fd, const void* b, size_t n, int f, const sockaddr* a, int l) { return w32_sendto(HostSock(fd), static_cast<const char*>(b), int(n), f, a, l); }
inline ssize_t recvfrom(int fd, void* b, size_t n, int f, sockaddr* a, socklen_t* l)
{
    int r = w32_recvfrom(HostSock(fd), static_cast<char*>(b), int(n), f, a, l);
    // a datagram larger than the buffer is an error on Windows (the data is there, cut): POSIX returns the cut size
    if (r < 0 && w32_WSAGetLastError() == 10040) return ssize_t(n);
    return r;
}
inline int getaddrinfo(const char* host, const char* port, const addrinfo* hints, addrinfo** res)
{
    HostNetEnsure();
    return w32_getaddrinfo(host, port, hints, res);
}
inline void freeaddrinfo(addrinfo* a) { w32_freeaddrinfo(a); }

inline const char* inet_ntop(int, const void* src, char* dst, size_t size)
{
    const uint8_t* b = static_cast<const uint8_t*>(src);   // (IPv4, network order)
    snprintf(dst, size, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    return dst;
}
inline char* inet_ntoa(in_addr a)
{
    static thread_local char buf[20];
    return const_cast<char*>(inet_ntop(AF_INET, &a, buf, sizeof(buf)));
}
inline int inet_aton(const char* s, in_addr* out)
{
    unsigned a, b, c, d;
    char tail;
    if (sscanf(s, "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail) != 4 || a > 255 || b > 255 || c > 255 || d > 255) return 0;
    out->s_addr = htonl((a << 24) | (b << 16) | (c << 8) | d);
    return 1;
}

inline int poll(pollfd* p, unsigned n, int ms)
{
    HostNetEnsure();
    if (!n) { if (ms > 0) w32_Sleep(ms); return 0; }
    std::vector<w32_pollfd> v(n);
    for (unsigned i = 0; i < n; i++) v[i] = { HostSock(p[i].fd), p[i].events, 0 };
    int r = w32_WSAPoll(v.data(), n, ms);
    if (r < 0) return -1;
    int ready = 0;
    for (unsigned i = 0; i < n; i++)
    {
        p[i].revents = p[i].fd < 0 ? 0 : v[i].revents;   // (a closed / unknown socket is POLLNVAL there: nothing to report)
        if (p[i].revents) ready++;
    }
    return ready;
}

namespace hostnet_detail
{
inline std::mutex& NbLock() { static std::mutex m; return m; }
inline std::unordered_map<int, bool>& NbMap() { static std::unordered_map<int, bool> m; return m; }
}
inline bool HostGetNonblock(int fd)
{
    std::lock_guard g(hostnet_detail::NbLock());
    auto it = hostnet_detail::NbMap().find(fd);
    return it != hostnet_detail::NbMap().end() && it->second;
}
inline void HostSetNonblock(int fd, bool on)
{
    unsigned long v = on ? 1 : 0;
    w32_ioctlsocket(HostSock(fd), long(0x8004667E), &v);   // FIONBIO
    std::lock_guard g(hostnet_detail::NbLock());
    hostnet_detail::NbMap()[fd] = on;
}
inline int HostAvail(int fd)
{
    unsigned long n = 0;
    w32_ioctlsocket(HostSock(fd), long(0x4004667F), &n);   // FIONREAD
    return int(n);
}

inline int HostNetErrno()
{
    int w = w32_WSAGetLastError();
    switch (w)
    {
    case 0: return errno;
    case 10035: return EWOULDBLOCK;
    case 10036: return EINPROGRESS;
    case 10038: return EBADF;
    case 10040: return EMSGSIZE;
    case 10048: return EADDRINUSE;
    case 10049: return EADDRNOTAVAIL;
    case 10051: return ENETUNREACH;
    case 10054: return ECONNRESET;
    case 10057: return ENOTCONN;
    case 10061: return ECONNREFUSED;
    case 10022: return EINVAL;
    default: return EIO;
    }
}
inline void HostSetNetErrno(int e) { w32_WSASetLastError(0); errno = e; }

inline ssize_t HostSend2(int fd, const void* a, size_t al, const void* b, size_t bl)
{
    std::vector<uint8_t> buf(al + bl);   // (Winsock datagrams are sent from one buffer)
    memcpy(buf.data(), a, al);
    memcpy(buf.data() + al, b, bl);
    return send(fd, buf.data(), buf.size(), 0);
}
inline ssize_t HostRecv2(int fd, void* a, size_t al, void* b, size_t bl)
{
    std::vector<uint8_t> buf(al + bl);
    ssize_t r = recv(fd, buf.data(), buf.size(), 0);
    if (r < 0 && w32_WSAGetLastError() == 10040) r = ssize_t(buf.size());   // (cut datagram: what fits)
    if (r <= 0) return r;
    size_t first = std::min<size_t>(size_t(r), al);
    memcpy(a, buf.data(), first);
    if (size_t(r) > al) memcpy(b, buf.data() + al, size_t(r) - al);
    return r;
}
inline ssize_t HostRead(int fd, void* b, size_t n) { return recv(fd, b, n, 0); }
inline ssize_t HostWrite(int fd, const void* b, size_t n) { return send(fd, b, n, 0); }
inline void HostThreadName(const char*) {}

// A connected pair: datagram = two UDP sockets on loopback connected to each other, stream = a loopback TCP connection.
inline int HostSocketPair(bool stream, int sv[2])
{
    int a = socket(AF_INET, stream ? SOCK_STREAM : SOCK_DGRAM, 0);
    if (a < 0) return -1;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int len = sizeof(addr);
    if (bind(a, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || getsockname(a, reinterpret_cast<sockaddr*>(&addr), &len) != 0)
    {
        HostClose(a);
        return -1;
    }
    if (stream)
    {
        int c = socket(AF_INET, SOCK_STREAM, 0);
        int d = -1;
        if (c >= 0 && w32_listen(HostSock(a), 1) == 0 && connect(c, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0)
        {
            uintptr_t acc = w32_accept(HostSock(a), nullptr, nullptr);
            if (acc != ~uintptr_t(0)) d = int(acc);
        }
        HostClose(a);
        if (c < 0 || d < 0) { if (c >= 0) HostClose(c); if (d >= 0) HostClose(d); return -1; }
        int one = 1;   // (small writes: no Nagle delay)
        w32_setsockopt(HostSock(c), 6, 1, reinterpret_cast<const char*>(&one), sizeof(one));
        w32_setsockopt(HostSock(d), 6, 1, reinterpret_cast<const char*>(&one), sizeof(one));
        sv[0] = c;
        sv[1] = d;
        return 0;
    }
    int b = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in addrB{};
    addrB.sin_family = AF_INET;
    addrB.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int lenB = sizeof(addrB);
    if (b < 0 || bind(b, reinterpret_cast<sockaddr*>(&addrB), sizeof(addrB)) != 0 ||
        getsockname(b, reinterpret_cast<sockaddr*>(&addrB), &lenB) != 0 || connect(a, reinterpret_cast<sockaddr*>(&addrB), sizeof(addrB)) != 0 ||
        connect(b, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0)
    {
        HostClose(a);
        if (b >= 0) HostClose(b);
        return -1;
    }
    sv[0] = a;
    sv[1] = b;
    return 0;
}
#endif
