#ifdef _WIN32
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600   // Vista on: inet_ntop
#  endif
#else
#  define _DEFAULT_SOURCE        // getaddrinfo, MSG_NOSIGNAL under -std=c99
#  define _POSIX_C_SOURCE 200112L
#endif
#include "net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <winsock2.h>
#  include <ws2tcpip.h>
typedef SOCKET Sock;
#  define BAD_SOCK INVALID_SOCKET
#  define close_sock closesocket
#  define WOULD_BLOCK() (WSAGetLastError() == WSAEWOULDBLOCK || WSAGetLastError() == WSAEINPROGRESS)
#else
#  include <sys/types.h>
#  include <sys/socket.h>
#  include <netinet/in.h>
#  include <netinet/tcp.h>
#  include <arpa/inet.h>
#  include <netdb.h>
#  include <fcntl.h>
#  include <unistd.h>
#  include <errno.h>
#  include <poll.h>
typedef int Sock;
#  define BAD_SOCK (-1)
#  define close_sock close
#  define WOULD_BLOCK() (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS)
#endif

typedef struct {
    uint8_t* data;
    size_t   len, cap, start;   // live bytes are [start, len)
} Buffer;

struct NetConn {
    Sock   sock;
    int    connecting, connected, failed;
    Buffer out, in;
    size_t consumed;   // of `in`, by the last net_next: dropped on the next call
    char   peer[64];
};

struct NetListener { Sock sock; };

static int started = 0;

int net_init(void) {
    if (started) return 1;
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 0;
#endif
    started = 1;
    return 1;
}

void net_shutdown(void) {
#ifdef _WIN32
    if (started) WSACleanup();
#endif
    started = 0;
}

static int set_nonblocking(Sock s) {
#ifdef _WIN32
    u_long on = 1;
    return ioctlsocket(s, FIONBIO, &on) == 0;
#else
    int flags = fcntl(s, F_GETFL, 0);
    return flags >= 0 && fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

static void set_nodelay(Sock s) {
    int on = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&on, sizeof(on));
}

static int buffer_reserve(Buffer* b, size_t more) {
    if (b->start > 0 && b->start == b->len) b->start = b->len = 0;
    if (b->len + more <= b->cap) return 1;
    // Slide what's left to the front before growing.
    if (b->start > 0) {
        memmove(b->data, b->data + b->start, b->len - b->start);
        b->len -= b->start;
        b->start = 0;
        if (b->len + more <= b->cap) return 1;
    }
    size_t cap = b->cap ? b->cap : 64 * 1024;
    while (cap < b->len + more) cap *= 2;
    uint8_t* grown = realloc(b->data, cap);
    if (!grown) return 0;
    b->data = grown;
    b->cap = cap;
    return 1;
}

static NetConn* conn_new(Sock s) {
    NetConn* c = calloc(1, sizeof(*c));
    if (!c) { close_sock(s); return NULL; }
    c->sock = s;
    return c;
}

static void conn_fail(NetConn* c) {
    if (c->sock != BAD_SOCK) close_sock(c->sock);
    c->sock = BAD_SOCK;
    c->failed = 1;
    c->connected = c->connecting = 0;
}

NetListener* net_listen(int port) {
    Sock s = socket(AF_INET6, SOCK_STREAM, 0);
    int v6 = s != BAD_SOCK;
    if (!v6) s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == BAD_SOCK) return NULL;
    int on = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&on, sizeof(on));
    int ok;
    if (v6) {
        int off = 0;   // both IPv6 and IPv4 on the one socket
        setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, (const char*)&off, sizeof(off));
        struct sockaddr_in6 a;
        memset(&a, 0, sizeof(a));
        a.sin6_family = AF_INET6;
        a.sin6_addr = in6addr_any;
        a.sin6_port = htons((uint16_t)port);
        ok = bind(s, (struct sockaddr*)&a, sizeof(a)) == 0;
    } else {
        struct sockaddr_in a;
        memset(&a, 0, sizeof(a));
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        a.sin_port = htons((uint16_t)port);
        ok = bind(s, (struct sockaddr*)&a, sizeof(a)) == 0;
    }
    if (!ok || listen(s, 4) != 0 || !set_nonblocking(s)) { close_sock(s); return NULL; }
    NetListener* l = calloc(1, sizeof(*l));
    if (!l) { close_sock(s); return NULL; }
    l->sock = s;
    return l;
}

void net_listen_close(NetListener* l) {
    if (!l) return;
    close_sock(l->sock);
    free(l);
}

static void describe_peer(NetConn* c, const struct sockaddr* a) {
    char host[48] = "?";
    int port = 0;
    if (a->sa_family == AF_INET6) {
        const struct sockaddr_in6* a6 = (const struct sockaddr_in6*)a;
        inet_ntop(AF_INET6, &a6->sin6_addr, host, sizeof(host));
        port = ntohs(a6->sin6_port);
    } else if (a->sa_family == AF_INET) {
        const struct sockaddr_in* a4 = (const struct sockaddr_in*)a;
        inet_ntop(AF_INET, &a4->sin_addr, host, sizeof(host));
        port = ntohs(a4->sin_port);
    }
    snprintf(c->peer, sizeof(c->peer), "%s port %d", host, port);
}

NetConn* net_accept(NetListener* l) {
    if (!l) return NULL;
    struct sockaddr_storage from;
    socklen_t len = sizeof(from);
    Sock s = accept(l->sock, (struct sockaddr*)&from, &len);
    if (s == BAD_SOCK) return NULL;
    if (!set_nonblocking(s)) { close_sock(s); return NULL; }
    set_nodelay(s);
    NetConn* c = conn_new(s);
    if (!c) return NULL;
    c->connected = 1;
    describe_peer(c, (struct sockaddr*)&from);
    return c;
}

NetConn* net_connect(const char* host, int port) {
    char service[16];
    snprintf(service, sizeof(service), "%d", port);
    struct addrinfo hints, *found = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, service, &hints, &found) != 0 || !found) return NULL;
    Sock s = socket(found->ai_family, found->ai_socktype, found->ai_protocol);
    if (s == BAD_SOCK || !set_nonblocking(s)) {
        if (s != BAD_SOCK) close_sock(s);
        freeaddrinfo(found);
        return NULL;
    }
    set_nodelay(s);
    NetConn* c = conn_new(s);
    if (!c) { freeaddrinfo(found); return NULL; }
    describe_peer(c, found->ai_addr);
    if (connect(s, found->ai_addr, (socklen_t)found->ai_addrlen) == 0) c->connected = 1;
    else if (WOULD_BLOCK()) c->connecting = 1;
    else conn_fail(c);
    freeaddrinfo(found);
    return c;
}

int net_connected(const NetConn* c) { return c && c->connected; }
int net_failed(const NetConn* c)    { return !c || c->failed; }
const char* net_peer(const NetConn* c) { return c ? c->peer : "?"; }

void net_close(NetConn* c) {
    if (!c) return;
    if (c->sock != BAD_SOCK) close_sock(c->sock);
    free(c->out.data);
    free(c->in.data);
    free(c);
}

int net_send(NetConn* c, uint8_t type, const void* data, size_t len) {
    if (!c || c->failed || len + 1 > NET_MESSAGE_MAX) return 0;
    if (!buffer_reserve(&c->out, len + 5)) { conn_fail(c); return 0; }
    uint32_t n = (uint32_t)(len + 1);
    uint8_t* p = c->out.data + c->out.len;
    p[0] = (uint8_t)n; p[1] = (uint8_t)(n >> 8); p[2] = (uint8_t)(n >> 16); p[3] = (uint8_t)(n >> 24);
    p[4] = type;
    if (len) memcpy(p + 5, data, len);
    c->out.len += len + 5;
    return 1;
}

size_t net_pending(const NetConn* c) { return c ? c->out.len - c->out.start : 0; }

// A connection still being made: whether it has been, or has failed.
static void finish_connecting(NetConn* c) {
#ifdef _WIN32
    fd_set w, e;
    FD_ZERO(&w); FD_ZERO(&e);
    FD_SET(c->sock, &w); FD_SET(c->sock, &e);
    struct timeval none = { 0, 0 };
    if (select(0, NULL, &w, &e, &none) <= 0) return;
    if (FD_ISSET(c->sock, &e)) { conn_fail(c); return; }
#else
    struct pollfd p = { c->sock, POLLOUT, 0 };
    if (poll(&p, 1, 0) <= 0) return;
#endif
    int err = 0;
    socklen_t len = sizeof(err);
    getsockopt(c->sock, SOL_SOCKET, SO_ERROR, (char*)&err, &len);
    if (err) { conn_fail(c); return; }
    c->connecting = 0;
    c->connected = 1;
}

void net_pump(NetConn* c) {
    if (!c || c->failed) return;
    if (c->connecting) finish_connecting(c);
    if (!c->connected) return;
    // Out: as much as the socket will take.
    while (c->out.start < c->out.len) {
        size_t left = c->out.len - c->out.start;
        int chunk = left > 1u << 20 ? 1 << 20 : (int)left;
#ifdef _WIN32
        int n = send(c->sock, (const char*)c->out.data + c->out.start, chunk, 0);
#else
        int n = (int)send(c->sock, c->out.data + c->out.start, (size_t)chunk, MSG_NOSIGNAL);
#endif
        if (n > 0) { c->out.start += (size_t)n; continue; }
        if (n < 0 && WOULD_BLOCK()) break;
        conn_fail(c);
        return;
    }
    if (c->out.start == c->out.len) c->out.start = c->out.len = 0;
    // In: whatever has come.
    for (;;) {
        if (!buffer_reserve(&c->in, 64 * 1024)) { conn_fail(c); return; }
#ifdef _WIN32
        int n = recv(c->sock, (char*)c->in.data + c->in.len, 64 * 1024, 0);
#else
        int n = (int)recv(c->sock, c->in.data + c->in.len, 64 * 1024, 0);
#endif
        if (n > 0) { c->in.len += (size_t)n; continue; }
        if (n < 0 && WOULD_BLOCK()) break;
        conn_fail(c);   // 0: they hung up
        return;
    }
}

int net_next(NetConn* c, uint8_t* type, const uint8_t** data, size_t* len) {
    if (!c) return 0;
    c->in.start += c->consumed;
    c->consumed = 0;
    size_t have = c->in.len - c->in.start;
    if (have < 5) return 0;
    const uint8_t* p = c->in.data + c->in.start;
    uint32_t n = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    if (n < 1 || n > NET_MESSAGE_MAX) { conn_fail(c); return 0; }
    if (have < 4 + (size_t)n) return 0;
    *type = p[4];
    *data = p + 5;
    *len = n - 1;
    c->consumed = 4 + (size_t)n;
    return 1;
}
