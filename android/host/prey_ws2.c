/* In-process loopback Winsock. CryEngine's local session binds UDP to
 * 127.0.0.1 and INADDR_ANY, posts overlapped receives, and loads ConnectEx
 * through WSAIoctl. Nothing here reaches a real network. */
#include "prey_ws2.h"
#include "win64.h"
#include "win64_kernel.h"

#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define SOCK_MAX 128
#define DGRAM_MAX 64
#define STREAM_MAX (256u * 1024u)
#define ACCEPT_MAX 16
#define HANDLE_BASE 0x5100ull
#define COMP_MAX 16
#define LOOPBACK 0x0100007fu

enum {
    WSAEINTR = 10004, WSAEFAULT = 10014, WSAEINVAL = 10022, WSAEMFILE = 10024,
    WSAEWOULDBLOCK = 10035, WSAENOTSOCK = 10038, WSAEDESTADDRREQ = 10039,
    WSAEMSGSIZE = 10040, WSAEPROTONOSUPPORT = 10043, WSAEOPNOTSUPP = 10045,
    WSAEAFNOSUPPORT = 10047, WSAEADDRINUSE = 10048, WSAEADDRNOTAVAIL = 10049,
    WSAEISCONN = 10056, WSAENOTCONN = 10057, WSAESHUTDOWN = 10058,
    WSAECONNREFUSED = 10061, WSAHOST_NOT_FOUND = 11001, WSA_IO_PENDING = 997
};

typedef struct dgram {
    uint32_t src_addr;
    uint16_t src_port;
    uint32_t len;
    uint8_t *data;
    struct dgram *next;
} dgram;

typedef struct sock {
    int used, type, bound, listening, connected, nonblock, reuse, reset;
    uint16_t port;
    uint32_t addr;
    uint16_t peer_port;
    uint32_t peer_addr;
    int peer;
    int accept_q[ACCEPT_MAX];
    int accept_n;
    int backlog;
    dgram *head, *tail;
    int dgram_n;
    uint8_t *stream;
    uint32_t stream_len, stream_cap;
    int accept_wait;
    uint64_t ax_sock, ax_buf, ax_bytes, ax_ov;
    uint32_t ax_data, ax_local, ax_remote;
    int recv_wait;
    uint64_t rx_bufs, rx_bytes, rx_flags, rx_from, rx_fromlen, rx_ov;
    uint32_t rx_count;
} sock;

typedef struct comp {
    uint64_t ov, port, key, event;
    uint32_t bytes;
    int post;
} comp;

static sock socks[SOCK_MAX];
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static int cond_ready;
static comp comps[COMP_MAX];
static int comp_n;
static uint16_t next_port = 40000;

static char host_name[] = "localhost";
static uint32_t host_loop = LOOPBACK;
static uint64_t host_alias;
static uint64_t host_list[2];
static struct {
    uint64_t name, aliases;
    uint16_t type, length;
    uint32_t pad;
    uint64_t list;
} host_ent;
static int host_ready;
static char ntoa_buf[16];
static void *ai_live[32];

static void ws_init(void) {
    pthread_condattr_t attr;
    pthread_condattr_init(&attr);
    pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    pthread_cond_init(&cv, &attr);
    pthread_condattr_destroy(&attr);
    cond_ready = 1;
}

static void lock(void) {
    pthread_once(&once, ws_init);
    pthread_mutex_lock(&mu);
}

static void unlock(void) { pthread_mutex_unlock(&mu); }

static uint16_t swap16(uint16_t v) { return (uint16_t)((v << 8) | (v >> 8)); }
static uint32_t swap32(uint32_t v) {
    return (v << 24) | ((v << 8) & 0x00ff0000u) | ((v >> 8) & 0x0000ff00u) | (v >> 24);
}

static void slog(int data, const char *fmt, ...) {
    static int n[2];
    int cap = data ? 24 : 80;
    va_list ap;
    if (n[data] >= cap) return;
    ++n[data];
    fputs("PREY_SOCK ", stderr);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

static int fail(CPU *c, uint32_t err) {
    win64_set_error(err);
    c->rax = (uint64_t)(int64_t)-1;
    return 1;
}

static int ok(CPU *c, uint64_t value) {
    win64_set_error(0);
    c->rax = value;
    return 1;
}

static uint64_t handle_of(int index) { return HANDLE_BASE + (uint64_t)index; }

static int index_of(uint64_t handle) {
    if (handle < HANDLE_BASE || handle >= HANDLE_BASE + SOCK_MAX) return -1;
    int index = (int)(handle - HANDLE_BASE);
    return socks[index].used ? index : -1;
}

static void host_prepare(void) {
    if (host_ready) return;
    host_ent.name = (uintptr_t)host_name;
    host_ent.aliases = (uintptr_t)&host_alias;
    host_ent.type = 2;
    host_ent.length = 4;
    host_list[0] = (uintptr_t)&host_loop;
    host_list[1] = 0;
    host_ent.list = (uintptr_t)host_list;
    host_ready = 1;
}

_Static_assert(sizeof(host_ent) == 32, "HOSTENT x64 size");

static int read_sa(uint64_t ptr, uint32_t len, uint16_t *port, uint32_t *addr) {
    unsigned char bytes[16];
    uint16_t family;
    if (!ptr || len < 16) return 0;
    memcpy(bytes, win64_pointer(ptr, 16, 0), 16);
    memcpy(&family, bytes, 2);
    if (family != 2) return 0;
    memcpy(port, bytes + 2, 2);
    memcpy(addr, bytes + 4, 4);
    return 1;
}

static void write_sa(uint64_t ptr, uint16_t port, uint32_t addr) {
    unsigned char bytes[16];
    uint16_t family = 2;
    if (!ptr) return;
    memset(bytes, 0, sizeof bytes);
    memcpy(bytes, &family, 2);
    memcpy(bytes + 2, &port, 2);
    memcpy(bytes + 4, &addr, 4);
    memcpy(win64_pointer(ptr, 16, 1), bytes, 16);
}

static int addr_ok(uint32_t bound, uint32_t dest) {
    if (dest == 0xffffffffu || bound == 0 || bound == dest) return 1;
    return 0;
}

static int port_busy(int self, int type, uint16_t port, uint32_t addr, int reuse) {
    for (int i = 0; i < SOCK_MAX; ++i) {
        sock *other = &socks[i];
        if (i == self || !other->used || !other->bound || other->type != type || other->port != port) continue;
        if (other->addr && addr && other->addr != addr) continue;
        if (reuse && other->reuse) continue;
        return 1;
    }
    return 0;
}

static uint16_t alloc_port(int self, int type) {
    for (int n = 0; n < 20000; ++n) {
        uint16_t host = next_port++;
        uint16_t net;
        if (next_port < 40000 || next_port > 60000) next_port = 40000;
        net = swap16(host);
        if (!port_busy(self, type, net, 0, 0)) return net;
    }
    return 0;
}

static void free_dgrams(sock *s) {
    dgram *d = s->head;
    while (d) {
        dgram *next = d->next;
        free(d->data);
        free(d);
        d = next;
    }
    s->head = s->tail = NULL;
    s->dgram_n = 0;
}

static void note_comp(uint64_t handle, uint64_t overlapped, uint32_t bytes) {
    comp *item;
    uint64_t port = 0, key = 0;
    if (comp_n >= COMP_MAX) return;
    item = &comps[comp_n++];
    memset(item, 0, sizeof *item);
    item->ov = overlapped;
    item->bytes = bytes;
    if (overlapped) memcpy(&item->event, win64_pointer(overlapped + 0x18, 8, 0), 8);
    if (win64_iocp_lookup(handle, &port, &key)) {
        item->post = 1;
        item->port = port;
        item->key = key;
    }
}

/* Releases the socket lock. Overlapped status is published before the packet. */
static void flush_comps(void) {
    comp local[COMP_MAX];
    int n = comp_n;
    if (n) memcpy(local, comps, (size_t)n * sizeof local[0]);
    comp_n = 0;
    unlock();
    for (int i = 0; i < n; ++i) {
        if (local[i].ov) {
            uint64_t status = 0, high = local[i].bytes;
            memcpy(win64_pointer(local[i].ov, 8, 1), &status, 8);
            memcpy(win64_pointer(local[i].ov + 8, 8, 1), &high, 8);
        }
        if (local[i].post) win64_iocp_post(local[i].port, local[i].bytes, local[i].key, local[i].ov);
        if (local[i].event) win64_kernel_set_event(local[i].event);
    }
}

static int associated(uint64_t handle) {
    uint64_t port, key;
    return win64_iocp_lookup(handle, &port, &key);
}

static uint32_t scatter(uint64_t bufs, uint32_t count, const uint8_t *data, uint32_t len) {
    uint32_t off = 0;
    if (!bufs || !count) return 0;
    for (uint32_t i = 0; i < count && off < len; ++i) {
        uint32_t blen = 0;
        uint64_t ptr = 0;
        uint32_t n;
        memcpy(&blen, win64_pointer(bufs + (uint64_t)i * 16, 4, 0), 4);
        memcpy(&ptr, win64_pointer(bufs + (uint64_t)i * 16 + 8, 8, 0), 8);
        n = blen;
        if (n > len - off) n = len - off;
        if (n && ptr) memcpy(win64_pointer(ptr, n, 1), data + off, n);
        off += n;
    }
    return off;
}

static uint8_t *gather(uint64_t bufs, uint32_t count, uint32_t *out_len) {
    uint32_t total = 0;
    uint8_t *block;
    uint32_t off = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t blen = 0;
        memcpy(&blen, win64_pointer(bufs + (uint64_t)i * 16, 4, 0), 4);
        if (total > 65507u - blen) return NULL;
        total += blen;
    }
    block = malloc(total ? total : 1);
    if (!block) return NULL;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t blen = 0;
        uint64_t ptr = 0;
        memcpy(&blen, win64_pointer(bufs + (uint64_t)i * 16, 4, 0), 4);
        memcpy(&ptr, win64_pointer(bufs + (uint64_t)i * 16 + 8, 8, 0), 8);
        if (blen && ptr) memcpy(block + off, win64_pointer(ptr, blen, 0), blen);
        off += blen;
    }
    *out_len = total;
    return block;
}

static int alloc_sock(int type) {
    for (int i = 0; i < SOCK_MAX; ++i) {
        if (socks[i].used) continue;
        memset(&socks[i], 0, sizeof socks[i]);
        socks[i].used = 1;
        socks[i].type = type;
        socks[i].peer = -1;
        return i;
    }
    return -1;
}

static void queue_dgram(sock *s, uint32_t src_addr, uint16_t src_port, const uint8_t *data, uint32_t len) {
    dgram *item;
    if (s->dgram_n >= DGRAM_MAX) return;
    item = calloc(1, sizeof *item);
    if (!item) return;
    item->data = malloc(len ? len : 1);
    if (!item->data) { free(item); return; }
    if (len) memcpy(item->data, data, len);
    item->len = len;
    item->src_addr = src_addr;
    item->src_port = src_port;
    if (s->tail) s->tail->next = item;
    else s->head = item;
    s->tail = item;
    ++s->dgram_n;
    pthread_cond_signal(&cv);
}

static void finish_recv(int index, const uint8_t *data, uint32_t len, uint32_t src_addr, uint16_t src_port) {
    sock *s = &socks[index];
    uint32_t wrote = scatter(s->rx_bufs, s->rx_count, data, len);
    uint32_t flags = 0;
    int32_t fromlen = 16;
    uint64_t overlapped = s->rx_ov;
    if (s->rx_bytes) memcpy(win64_pointer(s->rx_bytes, 4, 1), &wrote, 4);
    if (s->rx_flags) memcpy(win64_pointer(s->rx_flags, 4, 1), &flags, 4);
    if (s->rx_from) write_sa(s->rx_from, src_port, src_addr);
    if (s->rx_fromlen) memcpy(win64_pointer(s->rx_fromlen, 4, 1), &fromlen, 4);
    s->recv_wait = 0;
    note_comp(handle_of(index), overlapped, wrote);
}

static void give_dgram(int index, uint32_t src_addr, uint16_t src_port, const uint8_t *data, uint32_t len) {
    sock *s = &socks[index];
    if (!s->used || s->type != 2) return;
    if (s->connected && (s->peer_addr != src_addr || s->peer_port != src_port)) return;
    if (s->recv_wait) finish_recv(index, data, len, src_addr, src_port);
    else queue_dgram(s, src_addr, src_port, data, len);
}

static int stream_add(sock *s, const uint8_t *data, uint32_t len) {
    uint32_t need;
    if (!len) return 1;
    if (s->stream_len > STREAM_MAX || len > STREAM_MAX - s->stream_len) return 0;
    need = s->stream_len + len;
    if (s->stream_cap < need) {
        uint32_t cap = s->stream_cap ? s->stream_cap : 4096u;
        uint8_t *grown;
        while (cap < need) cap *= 2;
        grown = realloc(s->stream, cap);
        if (!grown) return 0;
        s->stream = grown;
        s->stream_cap = cap;
    }
    memcpy(s->stream + s->stream_len, data, len);
    s->stream_len += len;
    pthread_cond_signal(&cv);
    return 1;
}

static void fill_accept(int listener, int client) {
    sock *L = &socks[listener];
    sock *C = &socks[client];
    uint32_t local = L->addr ? L->addr : LOOPBACK;
    uint32_t remote = C->addr ? C->addr : LOOPBACK;
    uint32_t zero = 0;
    if (L->ax_buf && L->ax_local >= 16 && L->ax_remote >= 16)
        write_sa(L->ax_buf + L->ax_data, L->port, local);
    if (L->ax_buf && L->ax_remote >= 16)
        write_sa(L->ax_buf + L->ax_data + L->ax_local, C->port, remote);
    if (L->ax_bytes) memcpy(win64_pointer(L->ax_bytes, 4, 1), &zero, 4);
}

static void pair(int client, int server, uint32_t dst_addr, uint16_t dst_port) {
    socks[client].peer = server;
    socks[server].peer = client;
    socks[client].connected = 1;
    socks[server].connected = 1;
    socks[client].peer_addr = dst_addr;
    socks[client].peer_port = dst_port;
    socks[server].peer_addr = socks[client].addr ? socks[client].addr : LOOPBACK;
    socks[server].peer_port = socks[client].port;
    socks[server].bound = 1;
    socks[server].addr = dst_addr;
    socks[server].port = dst_port;
}

static int find_listener(uint32_t addr, uint16_t port) {
    for (int i = 0; i < SOCK_MAX; ++i) {
        sock *s = &socks[i];
        if (!s->used || !s->listening || !s->bound || s->port != port) continue;
        if (addr_ok(s->addr, addr)) return i;
    }
    return -1;
}

static int enqueue_client(int listener, int client) {
    sock *s = &socks[listener];
    if (s->accept_n >= s->backlog || s->accept_n >= ACCEPT_MAX) return 0;
    s->accept_q[s->accept_n++] = client;
    pthread_cond_signal(&cv);
    return 1;
}

static int take_client(int listener) {
    sock *s = &socks[listener];
    int client;
    if (!s->accept_n) return -1;
    client = s->accept_q[0];
    memmove(s->accept_q, s->accept_q + 1, (size_t)(s->accept_n - 1) * sizeof s->accept_q[0]);
    --s->accept_n;
    return client;
}

static int ensure_bound(int index) {
    sock *s = &socks[index];
    uint16_t port;
    if (s->bound) return 1;
    port = alloc_port(index, s->type);
    if (!port) return 0;
    s->bound = 1;
    s->port = port;
    s->addr = 0;
    return 1;
}

static void publish_udp(int index, uint32_t dst_addr, uint16_t dst_port, const uint8_t *data, uint32_t len) {
    sock *src = &socks[index];
    uint32_t from = src->addr ? src->addr : LOOPBACK;
    for (int i = 0; i < SOCK_MAX; ++i) {
        sock *dst = &socks[i];
        if (!dst->used || dst->type != 2 || !dst->bound || dst->port != dst_port) continue;
        if (!addr_ok(dst->addr, dst_addr)) continue;
        give_dgram(i, from, src->port, data, len);
    }
}

static int do_socket(CPU *c) {
    int family = (int)c->rcx, type = (int)c->rdx, protocol = (int)c->r8, index;
    if (family != 2) return fail(c, WSAEAFNOSUPPORT);
    if (type != 1 && type != 2) return fail(c, WSAEAFNOSUPPORT);
    if (type == 2 && protocol && protocol != 17) return fail(c, WSAEPROTONOSUPPORT);
    if (type == 1 && protocol && protocol != 6) return fail(c, WSAEPROTONOSUPPORT);
    lock();
    index = alloc_sock(type);
    unlock();
    if (index < 0) return fail(c, WSAEMFILE);
    slog(0, "socket type=%d protocol=%d handle=0x%" PRIx64, type, protocol, handle_of(index));
    return ok(c, handle_of(index));
}

static int do_bind(CPU *c) {
    int index = index_of(c->rcx);
    uint16_t port = 0;
    uint32_t addr = 0;
    sock *s;
    if (index < 0) return fail(c, WSAENOTSOCK);
    if (!read_sa(c->rdx, (uint32_t)c->r8, &port, &addr)) return fail(c, WSAEFAULT);
    lock();
    s = &socks[index];
    if (!port) port = alloc_port(index, s->type);
    if (!port || port_busy(index, s->type, port, addr, s->reuse)) {
        unlock();
        slog(0, "bind fail port=%u addr=%08x", swap16(port), addr);
        return fail(c, WSAEADDRINUSE);
    }
    s->bound = 1;
    s->port = port;
    s->addr = addr;
    unlock();
    slog(0, "bind handle=0x%" PRIx64 " port=%u addr=%08x", c->rcx, swap16(port), addr);
    return ok(c, 0);
}

static int do_closesocket(CPU *c) {
    int index = index_of(c->rcx);
    sock *s;
    if (index < 0) return fail(c, WSAENOTSOCK);
    lock();
    s = &socks[index];
    if (s->peer >= 0 && socks[s->peer].used) {
        socks[s->peer].peer = -1;
        socks[s->peer].reset = 1;
    }
    for (int i = 0; i < s->accept_n; ++i) {
        int client = s->accept_q[i];
        if (client >= 0 && socks[client].used) socks[client].reset = 1;
    }
    free_dgrams(s);
    free(s->stream);
    memset(s, 0, sizeof *s);
    pthread_cond_broadcast(&cv);
    unlock();
    win64_iocp_forget(c->rcx);
    slog(0, "closesocket handle=0x%" PRIx64, c->rcx);
    return ok(c, 0);
}

static int do_listen(CPU *c) {
    int index = index_of(c->rcx);
    int backlog = (int)c->rdx;
    if (index < 0) return fail(c, WSAENOTSOCK);
    lock();
    if (socks[index].type != 1 || !socks[index].bound) { unlock(); return fail(c, WSAEINVAL); }
    if (backlog < 1) backlog = 1;
    if (backlog > ACCEPT_MAX) backlog = ACCEPT_MAX;
    socks[index].listening = 1;
    socks[index].backlog = backlog;
    unlock();
    slog(0, "listen handle=0x%" PRIx64 " backlog=%d", c->rcx, backlog);
    return ok(c, 0);
}

static int connect_stream(int index, uint32_t addr, uint16_t port, uint64_t overlapped) {
    int listener = find_listener(addr, port);
    int server = -1;
    uint64_t listen_handle;
    if (listener < 0) return WSAECONNREFUSED;
    if (!ensure_bound(index)) return WSAEADDRINUSE;
    if (socks[listener].accept_wait) {
        server = index_of(socks[listener].ax_sock);
        if (server < 0) return WSAEINVAL;
        pair(index, server, addr, port);
        fill_accept(listener, index);
        listen_handle = handle_of(listener);
        note_comp(listen_handle, socks[listener].ax_ov, 0);
        socks[listener].accept_wait = 0;
    } else if (!enqueue_client(listener, index)) {
        return WSAECONNREFUSED;
    }
    socks[index].connected = 1;
    socks[index].peer_addr = addr;
    socks[index].peer_port = port;
    if (server >= 0) socks[index].peer = server;
    if (overlapped) note_comp(handle_of(index), overlapped, 0);
    return 0;
}

static int do_connect(CPU *c) {
    int index = index_of(c->rcx);
    uint16_t port = 0;
    uint32_t addr = 0;
    int status;
    if (index < 0) return fail(c, WSAENOTSOCK);
    if (!read_sa(c->rdx, (uint32_t)c->r8, &port, &addr)) return fail(c, WSAEFAULT);
    lock();
    comp_n = 0;
    if (socks[index].type == 2) {
        if (!ensure_bound(index)) { unlock(); return fail(c, WSAEADDRINUSE); }
        socks[index].connected = 1;
        socks[index].peer_addr = addr;
        socks[index].peer_port = port;
        unlock();
        slog(0, "connect udp handle=0x%" PRIx64 " port=%u", c->rcx, swap16(port));
        return ok(c, 0);
    }
    status = connect_stream(index, addr, port, 0);
    flush_comps();
    if (status) {
        slog(0, "connect fail handle=0x%" PRIx64 " wsa=%d", c->rcx, status);
        return fail(c, (uint32_t)status);
    }
    slog(0, "connect handle=0x%" PRIx64 " port=%u", c->rcx, swap16(port));
    return ok(c, 0);
}

static int do_accept(CPU *c) {
    int index = index_of(c->rcx);
    int client, server;
    uint32_t addr;
    uint16_t port;
    if (index < 0) return fail(c, WSAENOTSOCK);
    lock();
    if (!socks[index].listening) { unlock(); return fail(c, WSAEINVAL); }
    while (!socks[index].accept_n) {
        if (socks[index].nonblock) { unlock(); return fail(c, WSAEWOULDBLOCK); }
        pthread_cond_wait(&cv, &mu);
        if (!socks[index].used) { unlock(); return fail(c, WSAENOTSOCK); }
    }
    client = take_client(index);
    server = alloc_sock(1);
    if (client < 0 || server < 0) { unlock(); return fail(c, WSAEMFILE); }
    addr = socks[index].addr;
    port = socks[index].port;
    pair(client, server, addr, port);
    if (c->rdx) write_sa(c->rdx, socks[client].port, socks[client].addr ? socks[client].addr : LOOPBACK);
    if (c->r8) {
        int32_t len = 0;
        memcpy(&len, win64_pointer(c->r8, 4, 0), 4);
        if (len >= 16) {
            len = 16;
            memcpy(win64_pointer(c->r8, 4, 1), &len, 4);
        }
    }
    unlock();
    return ok(c, handle_of(server));
}

static int do_sendto(CPU *c, int has_to) {
    int index = index_of(c->rcx);
    uint32_t len = (uint32_t)c->r8;
    const uint8_t *data;
    uint16_t port = 0;
    uint32_t addr = 0;
    sock *s;
    if (index < 0) return fail(c, WSAENOTSOCK);
    if (len && !c->rdx) return fail(c, WSAEFAULT);
    if (len > 65507u) return fail(c, WSAEMSGSIZE);
    data = len ? win64_pointer(c->rdx, len, 0) : (const uint8_t *)"";
    if (has_to) {
        uint64_t to = win64_argument(c, 4);
        uint32_t tolen = (uint32_t)win64_argument(c, 5);
        if (!read_sa(to, tolen, &port, &addr)) return fail(c, WSAEFAULT);
    }
    lock();
    comp_n = 0;
    s = &socks[index];
    if (s->type == 1) {
        int peer = s->peer;
        if (!s->connected || peer < 0 || !socks[peer].used) { unlock(); return fail(c, WSAENOTCONN); }
        if (!stream_add(&socks[peer], data, len)) { unlock(); return fail(c, WSAEWOULDBLOCK); }
        if (socks[peer].recv_wait) {
            uint32_t wrote = scatter(socks[peer].rx_bufs, socks[peer].rx_count, socks[peer].stream, socks[peer].stream_len);
            uint32_t flags = 0;
            uint64_t overlapped = socks[peer].rx_ov;
            if (socks[peer].rx_bytes) memcpy(win64_pointer(socks[peer].rx_bytes, 4, 1), &wrote, 4);
            if (socks[peer].rx_flags) memcpy(win64_pointer(socks[peer].rx_flags, 4, 1), &flags, 4);
            if (wrote >= socks[peer].stream_len) socks[peer].stream_len = 0;
            else {
                memmove(socks[peer].stream, socks[peer].stream + wrote, socks[peer].stream_len - wrote);
                socks[peer].stream_len -= wrote;
            }
            socks[peer].recv_wait = 0;
            note_comp(handle_of(peer), overlapped, wrote);
        }
        flush_comps();
        return ok(c, len);
    }
    if (!has_to) {
        if (!s->connected) { unlock(); return fail(c, WSAEDESTADDRREQ); }
        addr = s->peer_addr;
        port = s->peer_port;
    }
    if (!ensure_bound(index)) { unlock(); return fail(c, WSAEADDRINUSE); }
    publish_udp(index, addr, port, data, len);
    flush_comps();
    slog(1, "sendto handle=0x%" PRIx64 " bytes=%u port=%u", c->rcx, len, swap16(port));
    return ok(c, len);
}

static int pop_dgram(sock *s, uint8_t **data, uint32_t *len, uint32_t *addr, uint16_t *port) {
    dgram *item = s->head;
    if (!item) return 0;
    s->head = item->next;
    if (!s->head) s->tail = NULL;
    --s->dgram_n;
    *data = item->data;
    *len = item->len;
    *addr = item->src_addr;
    *port = item->src_port;
    free(item);
    return 1;
}

static int do_recvfrom(CPU *c, int has_from) {
    int index = index_of(c->rcx);
    uint32_t cap = (uint32_t)c->r8;
    uint8_t *data = NULL;
    uint32_t len = 0, addr = 0;
    uint16_t port = 0;
    uint32_t wrote;
    sock *s;
    if (index < 0) return fail(c, WSAENOTSOCK);
    if (cap && !c->rdx) return fail(c, WSAEFAULT);
    lock();
    s = &socks[index];
    if (s->type == 1) {
        int peer = s->peer;
        while (!s->stream_len && !s->reset && s->connected && peer >= 0 && socks[peer].used) {
            if (s->nonblock) { unlock(); return fail(c, WSAEWOULDBLOCK); }
            pthread_cond_wait(&cv, &mu);
            if (!s->used) { unlock(); return fail(c, WSAENOTSOCK); }
            peer = s->peer;
        }
        if (!s->stream_len) { unlock(); return s->reset ? fail(c, 10054) : ok(c, 0); }
        wrote = s->stream_len < cap ? s->stream_len : cap;
        if (wrote && c->rdx) memcpy(win64_pointer(c->rdx, wrote, 1), s->stream, wrote);
        memmove(s->stream, s->stream + wrote, s->stream_len - wrote);
        s->stream_len -= wrote;
        unlock();
        return ok(c, wrote);
    }
    while (!pop_dgram(s, &data, &len, &addr, &port)) {
        if (s->nonblock) { unlock(); return fail(c, WSAEWOULDBLOCK); }
        pthread_cond_wait(&cv, &mu);
        if (!socks[index].used) { unlock(); return fail(c, WSAENOTSOCK); }
        s = &socks[index];
    }
    wrote = len < cap ? len : cap;
    if (wrote && c->rdx) memcpy(win64_pointer(c->rdx, wrote, 1), data, wrote);
    if (has_from) {
        uint64_t from = win64_argument(c, 4);
        uint64_t fromlen = win64_argument(c, 5);
        int32_t have = 0;
        if (fromlen) memcpy(&have, win64_pointer(fromlen, 4, 0), 4);
        if (from && have >= 16) {
            write_sa(from, port, addr);
            have = 16;
            memcpy(win64_pointer(fromlen, 4, 1), &have, 4);
        }
    }
    free(data);
    unlock();
    slog(1, "recvfrom handle=0x%" PRIx64 " bytes=%u", c->rcx, wrote);
    return ok(c, wrote);
}

static int do_wsasendto(CPU *c, int has_to) {
    int index = index_of(c->rcx);
    uint32_t count = (uint32_t)c->r8;
    uint64_t bytes_ptr = c->r9;
    uint64_t to = 0, overlapped;
    uint32_t tolen = 0, len = 0;
    uint16_t port = 0;
    uint32_t addr = 0;
    uint8_t *block;
    int pend;
    if (index < 0) return fail(c, WSAENOTSOCK);
    if (count && !c->rdx) return fail(c, WSAEFAULT);
    block = count ? gather(c->rdx, count, &len) : malloc(1);
    if (!block) return fail(c, len ? WSAEMSGSIZE : WSAEFAULT);
    if (!count) len = 0;
    if (has_to) {
        to = win64_argument(c, 5);
        tolen = (uint32_t)win64_argument(c, 6);
        overlapped = win64_argument(c, 7);
        if (!read_sa(to, tolen, &port, &addr)) { free(block); return fail(c, WSAEFAULT); }
    } else {
        overlapped = win64_argument(c, 5);
    }
    lock();
    comp_n = 0;
    pend = overlapped && associated(c->rcx);
    if (socks[index].type == 2) {
        if (!has_to) {
            if (!socks[index].connected) { free(block); unlock(); return fail(c, WSAEDESTADDRREQ); }
            addr = socks[index].peer_addr;
            port = socks[index].peer_port;
        }
        if (!ensure_bound(index)) { free(block); unlock(); return fail(c, WSAEADDRINUSE); }
        publish_udp(index, addr, port, block, len);
    } else {
        int peer = socks[index].peer;
        if (!socks[index].connected || peer < 0 || !socks[peer].used) {
            free(block); unlock(); return fail(c, WSAENOTCONN);
        }
        if (!stream_add(&socks[peer], block, len)) { free(block); unlock(); return fail(c, WSAEWOULDBLOCK); }
    }
    free(block);
    if (overlapped) note_comp(c->rcx, overlapped, len);
    else if (bytes_ptr) memcpy(win64_pointer(bytes_ptr, 4, 1), &len, 4);
    flush_comps();
    slog(1, "WSASend%s handle=0x%" PRIx64 " bytes=%u pending=%d", has_to ? "To" : "", c->rcx, len, pend);
    if (pend) return fail(c, WSA_IO_PENDING);
    if (bytes_ptr && !overlapped) { /* already stored */ }
    if (!overlapped && bytes_ptr) return ok(c, 0);
    if (!pend && bytes_ptr) memcpy(win64_pointer(bytes_ptr, 4, 1), &len, 4);
    return ok(c, 0);
}

static int do_wsarecvfrom(CPU *c, int has_from) {
    int index = index_of(c->rcx);
    uint32_t count = (uint32_t)c->r8;
    uint64_t bytes_ptr = c->r9;
    uint64_t flags_ptr, from = 0, fromlen = 0, overlapped;
    uint8_t *data = NULL;
    uint32_t len = 0, addr = 0;
    uint16_t port = 0;
    int pend;
    sock *s;
    if (index < 0) return fail(c, WSAENOTSOCK);
    if (has_from) {
        flags_ptr = win64_argument(c, 4);
        from = win64_argument(c, 5);
        fromlen = win64_argument(c, 6);
        overlapped = win64_argument(c, 7);
    } else {
        flags_ptr = win64_argument(c, 4);
        overlapped = win64_argument(c, 5);
    }
    lock();
    comp_n = 0;
    s = &socks[index];
    pend = overlapped != 0;
    if (s->type == 2 && pop_dgram(s, &data, &len, &addr, &port)) {
        uint32_t wrote = scatter(c->rdx, count, data, len);
        uint32_t flags = 0;
        int32_t flen = 16;
        free(data);
        if (bytes_ptr) memcpy(win64_pointer(bytes_ptr, 4, 1), &wrote, 4);
        if (flags_ptr) memcpy(win64_pointer(flags_ptr, 4, 1), &flags, 4);
        if (from) write_sa(from, port, addr);
        if (fromlen) memcpy(win64_pointer(fromlen, 4, 1), &flen, 4);
        if (pend && associated(c->rcx)) {
            note_comp(c->rcx, overlapped, wrote);
            flush_comps();
            slog(1, "WSARecvFrom ready-pending handle=0x%" PRIx64 " bytes=%u", c->rcx, wrote);
            return fail(c, WSA_IO_PENDING);
        }
        unlock();
        slog(1, "WSARecvFrom ready handle=0x%" PRIx64 " bytes=%u", c->rcx, wrote);
        return ok(c, 0);
    }
    if (s->type == 1 && s->stream_len && s->connected) {
        uint32_t wrote = scatter(c->rdx, count, s->stream, s->stream_len);
        uint32_t flags = 0;
        if (wrote >= s->stream_len) s->stream_len = 0;
        else {
            memmove(s->stream, s->stream + wrote, s->stream_len - wrote);
            s->stream_len -= wrote;
        }
        if (bytes_ptr) memcpy(win64_pointer(bytes_ptr, 4, 1), &wrote, 4);
        if (flags_ptr) memcpy(win64_pointer(flags_ptr, 4, 1), &flags, 4);
        if (overlapped && associated(c->rcx)) {
            note_comp(c->rcx, overlapped, wrote);
            flush_comps();
            slog(1, "WSARecv stream-pending handle=0x%" PRIx64 " bytes=%u", c->rcx, wrote);
            return fail(c, WSA_IO_PENDING);
        }
        unlock();
        slog(1, "WSARecv stream handle=0x%" PRIx64 " bytes=%u", c->rcx, wrote);
        return ok(c, 0);
    }
    if (!pend) {
        if (s->nonblock || s->type == 2) { unlock(); return fail(c, WSAEWOULDBLOCK); }
        unlock();
        return fail(c, WSAEWOULDBLOCK);
    }
    s->recv_wait = 1;
    s->rx_bufs = c->rdx;
    s->rx_count = count;
    s->rx_bytes = bytes_ptr;
    s->rx_flags = flags_ptr;
    s->rx_from = from;
    s->rx_fromlen = fromlen;
    s->rx_ov = overlapped;
    unlock();
    slog(1, "WSARecv%s pending handle=0x%" PRIx64, has_from ? "From" : "", c->rcx);
    return fail(c, WSA_IO_PENDING);
}

static int do_setsockopt(CPU *c) {
    int index = index_of(c->rcx);
    int level = (int)c->rdx, opt = (int)c->r8;
    uint32_t value = 0;
    if (index < 0) return fail(c, WSAENOTSOCK);
    if (c->r9 && win64_argument(c, 4) >= 4) memcpy(&value, win64_pointer(c->r9, 4, 0), 4);
    lock();
    if ((uint32_t)level == 0xffffu && opt == 4) socks[index].reuse = value != 0;
    unlock();
    return ok(c, 0);
}

static int do_ioctlsocket(CPU *c) {
    int index = index_of(c->rcx);
    uint32_t code = (uint32_t)c->rdx;
    uint32_t value = 0;
    if (index < 0) return fail(c, WSAENOTSOCK);
    if (!c->r8) return fail(c, WSAEFAULT);
    if (code == 0x8004667eu) {
        memcpy(&value, win64_pointer(c->r8, 4, 0), 4);
        lock();
        socks[index].nonblock = value != 0;
        unlock();
        slog(0, "FIONBIO handle=0x%" PRIx64 " on=%u", c->rcx, value);
        return ok(c, 0);
    }
    if (code == 0x4004667fu) {
        uint32_t have = 0;
        lock();
        if (socks[index].type == 2 && socks[index].head) have = socks[index].head->len;
        else have = socks[index].stream_len;
        unlock();
        memcpy(win64_pointer(c->r8, 4, 1), &have, 4);
        return ok(c, 0);
    }
    slog(0, "ioctl handle=0x%" PRIx64 " code=0x%x", c->rcx, code);
    return ok(c, 0);
}

static int do_getsockname(CPU *c, int peer) {
    int index = index_of(c->rcx);
    int32_t len = 0;
    sock *s;
    if (index < 0) return fail(c, WSAENOTSOCK);
    if (!c->rdx || !c->r8) return fail(c, WSAEFAULT);
    memcpy(&len, win64_pointer(c->r8, 4, 0), 4);
    if (len < 16) return fail(c, WSAEFAULT);
    lock();
    s = &socks[index];
    if (peer && !s->connected) { unlock(); return fail(c, WSAENOTCONN); }
    write_sa(c->rdx, peer ? s->peer_port : s->port, peer ? s->peer_addr : s->addr);
    unlock();
    len = 16;
    memcpy(win64_pointer(c->r8, 4, 1), &len, 4);
    return ok(c, 0);
}

static int do_shutdown(CPU *c) {
    int index = index_of(c->rcx);
    if (index < 0) return fail(c, WSAENOTSOCK);
    (void)c->rdx;
    return ok(c, 0);
}

static int fd_ready_read(const sock *s) {
    if (!s->used) return 0;
    if (s->listening && s->accept_n) return 1;
    if (s->type == 2 && s->head) return 1;
    if (s->type == 1 && (s->stream_len || s->reset)) return 1;
    return 0;
}

static int fd_ready_write(const sock *s) {
    if (!s->used || s->listening) return 0;
    if (s->type == 2) return 1;
    return s->connected && s->stream_len < STREAM_MAX;
}

typedef struct {
    uint32_t count;
    uint64_t handles[64];
} fd_snap;

/* Copy the caller's sockets once. Rewriting the fd_set before the wait drops
 * the inputs, so a datagram that arrives during the wait is never seen. */
static void snap_set(uint64_t set, fd_snap *out) {
    memset(out, 0, sizeof *out);
    if (!set) return;
    memcpy(&out->count, win64_pointer(set, 4, 0), 4);
    if (out->count > 64) out->count = 64;
    for (uint32_t i = 0; i < out->count; ++i)
        memcpy(&out->handles[i], win64_pointer(set + 8 + (uint64_t)i * 8, 8, 0), 8);
}

static int snap_ready(const fd_snap *snap, uint32_t i, int write) {
    int index = index_of(snap->handles[i]);
    if (index < 0) return 0;
    return write ? fd_ready_write(&socks[index]) : fd_ready_read(&socks[index]);
}

static uint32_t ready_count(const fd_snap *snap, int write) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < snap->count; ++i) if (snap_ready(snap, i, write)) ++n;
    return n;
}

static uint32_t write_ready(uint64_t set, const fd_snap *snap, int write) {
    uint32_t keep = 0;
    uint64_t ready[64];
    if (!set) return 0;
    for (uint32_t i = 0; i < snap->count; ++i)
        if (snap_ready(snap, i, write)) ready[keep++] = snap->handles[i];
    memcpy(win64_pointer(set, 4, 1), &keep, 4);
    if (keep) memcpy(win64_pointer(set + 8, (size_t)keep * 8, 1), ready, (size_t)keep * 8);
    return keep;
}

static int do_select(CPU *c) {
    uint64_t read_set = c->rdx, write_set = c->r8, except_set = c->r9, timeout = win64_argument(c, 4);
    fd_snap *rd = calloc(1, sizeof *rd);
    fd_snap *wr = calloc(1, sizeof *wr);
    struct timespec deadline;
    int timed = timeout != 0;
    int32_t sec = 0, usec = 0;
    uint32_t n;
    if (!rd || !wr) { free(rd); free(wr); return fail(c, WSAEMFILE); }
    snap_set(read_set, rd);
    snap_set(write_set, wr);
    if (timed) {
        memcpy(&sec, win64_pointer(timeout, 4, 0), 4);
        memcpy(&usec, win64_pointer(timeout + 4, 4, 0), 4);
        clock_gettime(CLOCK_MONOTONIC, &deadline);
        deadline.tv_sec += sec;
        deadline.tv_nsec += (long)usec * 1000L;
        if (deadline.tv_nsec >= 1000000000L) { deadline.tv_sec += 1; deadline.tv_nsec -= 1000000000L; }
    }
    lock();
    for (;;) {
        n = ready_count(rd, 0) + ready_count(wr, 1);
        if (n || (timed && sec == 0 && usec == 0)) break;
        if (timed) {
            if (pthread_cond_timedwait(&cv, &mu, &deadline) == ETIMEDOUT) break;
        } else pthread_cond_wait(&cv, &mu);
    }
    n = write_ready(read_set, rd, 0) + write_ready(write_set, wr, 1);
    if (except_set) {
        uint32_t zero = 0;
        memcpy(win64_pointer(except_set, 4, 1), &zero, 4);
    }
    unlock();
    free(rd);
    free(wr);
    return ok(c, n);
}

static int do_fdisset(CPU *c) {
    uint32_t count = 0;
    int hit = 0;
    if (!c->rdx) return ok(c, 0);
    memcpy(&count, win64_pointer(c->rdx, 4, 0), 4);
    if (count > 64) count = 64;
    for (uint32_t i = 0; i < count; ++i) {
        uint64_t handle = 0;
        memcpy(&handle, win64_pointer(c->rdx + 8 + (uint64_t)i * 8, 8, 0), 8);
        if (handle == c->rcx) hit = 1;
    }
    return ok(c, (uint64_t)hit);
}

static int do_gethostname(CPU *c) {
    int len = (int)c->rdx;
    if (!c->rcx || len < 10) return fail(c, WSAEFAULT);
    memcpy(win64_pointer(c->rcx, 10, 1), "localhost", 10);
    return ok(c, 0);
}

static int local_name(const char *name) {
    return !name || !name[0] || !strcmp(name, "localhost") || !strcmp(name, "127.0.0.1");
}

static int do_gethostbyname(CPU *c) {
    const char *name;
    if (!c->rcx) return fail(c, WSAEFAULT);
    name = win64_string_a(c->rcx);
    host_prepare();
    if (!local_name(name)) {
        c->rax = 0;
        win64_set_error(WSAHOST_NOT_FOUND);
        return 1;
    }
    return ok(c, (uintptr_t)&host_ent);
}

static int do_inet_addr(CPU *c) {
    const char *text;
    unsigned a, b, d, e;
    char tail;
    if (!c->rcx) return ok(c, 0xffffffffu);
    text = win64_string_a(c->rcx);
    if (sscanf(text, "%u.%u.%u.%u%c", &a, &b, &d, &e, &tail) != 4 || a > 255 || b > 255 || d > 255 || e > 255)
        return ok(c, 0xffffffffu);
    return ok(c, (uint32_t)(e << 24 | d << 16 | b << 8 | a));
}

static int do_inet_ntoa(CPU *c) {
    uint32_t addr = (uint32_t)c->rcx;
    snprintf(ntoa_buf, sizeof ntoa_buf, "%u.%u.%u.%u", addr & 255u, (addr >> 8) & 255u, (addr >> 16) & 255u, addr >> 24);
    return ok(c, (uintptr_t)ntoa_buf);
}

static int do_getaddrinfo(CPU *c) {
    const char *node = c->rcx ? win64_string_a(c->rcx) : NULL;
    const char *service = c->rdx ? win64_string_a(c->rdx) : NULL;
    int32_t family = 2, socktype = 0, protocol = 0, flags = 0;
    unsigned char *block;
    uint32_t addr = LOOPBACK;
    uint16_t port = 0;
    uint64_t canon, pointer, addrlen = 16, next = 0;
    int slot = -1;
    if (c->r8) {
        memcpy(&flags, win64_pointer(c->r8, 4, 0), 4);
        memcpy(&family, win64_pointer(c->r8 + 4, 4, 0), 4);
        memcpy(&socktype, win64_pointer(c->r8 + 8, 4, 0), 4);
        memcpy(&protocol, win64_pointer(c->r8 + 12, 4, 0), 4);
    }
    if (family == 23) return fail(c, WSAEAFNOSUPPORT);
    if (node && !local_name(node) && strcmp(node, "0.0.0.0")) {
        c->rax = WSAHOST_NOT_FOUND;
        win64_set_error(WSAHOST_NOT_FOUND);
        return 1;
    }
    if (!node && (flags & 1)) addr = 0;
    if (node && !strcmp(node, "0.0.0.0")) addr = 0;
    if (service && service[0]) port = swap16((uint16_t)atoi(service));
    block = calloc(1, 48 + 16 + 64);
    if (!block) return fail(c, WSAEMFILE);
    for (int i = 0; i < 32; ++i) if (!ai_live[i]) { slot = i; break; }
    if (slot < 0) { free(block); return fail(c, WSAEMFILE); }
    ai_live[slot] = block;
    memcpy(block + 48, &(uint16_t){2}, 2);
    memcpy(block + 50, &port, 2);
    memcpy(block + 52, &addr, 4);
    memcpy(block + 64, "localhost", 10);
    canon = (uintptr_t)(block + 64);
    pointer = (uintptr_t)(block + 48);
    memcpy(block + 0, &flags, 4);
    family = 2;
    memcpy(block + 4, &family, 4);
    memcpy(block + 8, &socktype, 4);
    memcpy(block + 12, &protocol, 4);
    memcpy(block + 16, &addrlen, 8);
    memcpy(block + 24, &canon, 8);
    memcpy(block + 32, &pointer, 8);
    memcpy(block + 40, &next, 8);
    if (c->r9) memcpy(win64_pointer(c->r9, 8, 1), &(uint64_t){(uintptr_t)block}, 8);
    return ok(c, 0);
}

static int do_freeaddrinfo(CPU *c) {
    for (int i = 0; i < 32; ++i) if (ai_live[i] && (uintptr_t)ai_live[i] == c->rcx) {
        free(ai_live[i]);
        ai_live[i] = NULL;
    }
    return ok(c, 0);
}

static int do_getnameinfo(CPU *c) {
    uint16_t port = 0;
    uint32_t addr = 0;
    char service[8];
    uint64_t host = c->r8;
    uint32_t host_len = (uint32_t)c->r9;
    uint64_t serv = win64_argument(c, 4);
    uint32_t serv_len = (uint32_t)win64_argument(c, 5);
    size_t n;
    if (!read_sa(c->rcx, (uint32_t)c->rdx, &port, &addr)) return fail(c, WSAEFAULT);
    (void)addr;
    if (host) {
        if (host_len < 10) return fail(c, WSAEFAULT);
        memcpy(win64_pointer(host, 10, 1), "localhost", 10);
    } else if (host_len) return fail(c, WSAEFAULT);
    snprintf(service, sizeof service, "%u", swap16(port));
    n = strlen(service) + 1;
    if (serv) {
        if (n > serv_len) return fail(c, WSAEFAULT);
        memcpy(win64_pointer(serv, n, 1), service, n);
    } else if (serv_len) return fail(c, WSAEFAULT);
    return ok(c, 0);
}

static const unsigned char CONNECTEX_GUID[16] = {
    0xB9, 0x07, 0xA2, 0x25, 0xF3, 0xDD, 0x60, 0x46,
    0x8E, 0xE9, 0x76, 0xE5, 0x8C, 0x74, 0x06, 0x3E
};

static int do_wsaioctl(CPU *c) {
    uint32_t code = (uint32_t)c->rdx;
    uint64_t out = win64_argument(c, 4);
    uint32_t out_len = (uint32_t)win64_argument(c, 5);
    uint64_t returned = win64_argument(c, 6);
    if (code == 0xC8000006u && c->r8 && (uint32_t)c->r9 >= 16 && out && out_len >= 8) {
        unsigned char guid[16];
        memcpy(guid, win64_pointer(c->r8, 16, 0), 16);
        if (!memcmp(guid, CONNECTEX_GUID, 16)) {
            uint64_t fn = PREY_CONNECTEX_SENTINEL;
            uint32_t bytes = 8;
            memcpy(win64_pointer(out, 8, 1), &fn, 8);
            if (returned) memcpy(win64_pointer(returned, 4, 1), &bytes, 4);
            slog(0, "WSAIoctl ConnectEx");
            return ok(c, 0);
        }
    }
    if (code == 0x9800000cu || code == 0x8004667eu || code == 0x4004667fu) {
        if (code == 0x8004667eu) return do_ioctlsocket(c);
        if (returned) {
            uint32_t zero = 0;
            memcpy(win64_pointer(returned, 4, 1), &zero, 4);
        }
        return ok(c, 0);
    }
    slog(0, "WSAIoctl miss code=0x%x", code);
    return fail(c, WSAEOPNOTSUPP);
}

static int do_acceptex(CPU *c) {
    int listener = index_of(c->rcx);
    int server = index_of(c->rdx);
    uint32_t data_len = (uint32_t)c->r9;
    uint32_t local_len = (uint32_t)win64_argument(c, 4);
    uint32_t remote_len = (uint32_t)win64_argument(c, 5);
    uint64_t bytes = win64_argument(c, 6);
    uint64_t overlapped = win64_argument(c, 7);
    int client;
    if (listener < 0 || server < 0) {
        win64_set_error(WSAENOTSOCK);
        c->rax = 0;
        return 1;
    }
    lock();
    comp_n = 0;
    if (!socks[listener].listening) { unlock(); win64_set_error(WSAEINVAL); c->rax = 0; return 1; }
    client = take_client(listener);
    if (client >= 0) {
        pair(client, server, socks[listener].addr, socks[listener].port);
        socks[listener].ax_buf = c->r8;
        socks[listener].ax_data = data_len;
        socks[listener].ax_local = local_len;
        socks[listener].ax_remote = remote_len;
        socks[listener].ax_bytes = bytes;
        fill_accept(listener, client);
        if (overlapped && associated(c->rcx)) {
            note_comp(c->rcx, overlapped, 0);
            flush_comps();
            slog(0, "AcceptEx pending-ready listen=0x%" PRIx64, c->rcx);
            win64_set_error(WSA_IO_PENDING);
            c->rax = 0;
            return 1;
        }
        unlock();
        slog(0, "AcceptEx ready listen=0x%" PRIx64, c->rcx);
        return ok(c, 1);
    }
    socks[listener].accept_wait = 1;
    socks[listener].ax_sock = c->rdx;
    socks[listener].ax_buf = c->r8;
    socks[listener].ax_data = data_len;
    socks[listener].ax_local = local_len;
    socks[listener].ax_remote = remote_len;
    socks[listener].ax_bytes = bytes;
    socks[listener].ax_ov = overlapped;
    unlock();
    slog(0, "AcceptEx wait listen=0x%" PRIx64, c->rcx);
    win64_set_error(overlapped ? WSA_IO_PENDING : WSAEWOULDBLOCK);
    c->rax = 0;
    return 1;
}

static int do_getsockaddrs(CPU *c) {
    uint32_t data_len = (uint32_t)c->rdx;
    uint32_t local_len = (uint32_t)c->r8;
    uint32_t remote_len = (uint32_t)c->r9;
    uint64_t local = c->rcx + data_len;
    uint64_t remote = local + local_len;
    int32_t llen = 16, rlen = 16;
    uint64_t local_ptr = win64_argument(c, 4);
    uint64_t local_len_ptr = win64_argument(c, 5);
    uint64_t remote_ptr = win64_argument(c, 6);
    uint64_t remote_len_ptr = win64_argument(c, 7);
    (void)remote_len;
    if (local_ptr) memcpy(win64_pointer(local_ptr, 8, 1), &local, 8);
    if (remote_ptr) memcpy(win64_pointer(remote_ptr, 8, 1), &remote, 8);
    if (local_len_ptr) memcpy(win64_pointer(local_len_ptr, 4, 1), &llen, 4);
    if (remote_len_ptr) memcpy(win64_pointer(remote_len_ptr, 4, 1), &rlen, 4);
    return ok(c, 0);
}

static int named(const char *name, int ordinal, const char *text) {
    if (name[0] == '#') {
        int value = 0;
        for (const char *p = name + 1; *p; ++p) {
            if (*p < '0' || *p > '9') return 0;
            value = value * 10 + (*p - '0');
        }
        return value == ordinal;
    }
    return !strcmp(name, text);
}

static int do_startup(CPU *c) {
    unsigned char *data;
    uint16_t version = 0x0202, sockets = 32767, datagram = 65467;
    static int logged;
    if (!c->rdx) { c->rax = 10022; return 1; }
    data = win64_pointer(c->rdx, 408, 1);
    memset(data, 0, 408);
    memcpy(data + 0, &version, 2);
    memcpy(data + 2, &version, 2);
    memcpy(data + 4, "WinSock 2.0", 12);
    memcpy(data + 261, "Running", 8);
    memcpy(data + 390, &sockets, 2);
    memcpy(data + 392, &datagram, 2);
    if (logged < 4) {
        fprintf(stderr, "PREY_WSASTARTUP requested=0x%x version=0x%x\n", (unsigned)(uint16_t)c->rcx, version);
        ++logged;
    }
    return ok(c, 0);
}

void prey_ws2_connectex(CPU *c) {
    int index = index_of(c->rcx);
    uint16_t port = 0;
    uint32_t addr = 0;
    uint64_t overlapped = win64_argument(c, 6);
    int status;
    if (index < 0) { win64_set_error(WSAENOTSOCK); c->rax = 0; return; }
    if (!read_sa(c->rdx, (uint32_t)c->r8, &port, &addr)) { win64_set_error(WSAEFAULT); c->rax = 0; return; }
    lock();
    comp_n = 0;
    if (socks[index].type == 2) {
        if (!ensure_bound(index)) { unlock(); win64_set_error(WSAEADDRINUSE); c->rax = 0; return; }
        socks[index].connected = 1;
        socks[index].peer_addr = addr;
        socks[index].peer_port = port;
    } else {
        status = connect_stream(index, addr, port, overlapped);
        if (status) {
            flush_comps();
            slog(0, "ConnectEx fail wsa=%d", status);
            win64_set_error((uint32_t)status);
            c->rax = 0;
            return;
        }
    }
    if (overlapped && associated(c->rcx)) {
        if (socks[index].type == 2) note_comp(c->rcx, overlapped, 0);
        flush_comps();
        slog(0, "ConnectEx pending handle=0x%" PRIx64 " port=%u", c->rcx, swap16(port));
        win64_set_error(WSA_IO_PENDING);
        c->rax = 0;
        return;
    }
    flush_comps();
    slog(0, "ConnectEx handle=0x%" PRIx64 " port=%u", c->rcx, swap16(port));
    win64_set_error(0);
    c->rax = 1;
}

int prey_ws2_import(CPU *c, const char *dll, const char *name) {
    if (!dll || !name) return 0;
    pthread_once(&once, ws_init);
    if (!strcasecmp(dll, "mswsock.dll")) {
        if (!strcmp(name, "AcceptEx")) return do_acceptex(c);
        if (!strcmp(name, "GetAcceptExSockaddrs")) return do_getsockaddrs(c);
        return 0;
    }
    if (strcasecmp(dll, "ws2_32.dll")) return 0;
    if (named(name, 8, "htonl") || named(name, 14, "ntohl")) { c->rax = swap32((uint32_t)c->rcx); win64_set_error(0); return 1; }
    if (named(name, 9, "htons") || named(name, 15, "ntohs")) {
        uint16_t v = (uint16_t)c->rcx;
        c->rax = swap16(v);
        win64_set_error(0);
        return 1;
    }
    if (named(name, 115, "WSAStartup")) return do_startup(c);
    if (named(name, 116, "WSACleanup")) return ok(c, 0);
    if (named(name, 111, "WSAGetLastError")) { c->rax = win64_get_error(); return 1; }
    if (named(name, 23, "socket")) return do_socket(c);
    if (named(name, 2, "bind")) return do_bind(c);
    if (named(name, 3, "closesocket")) return do_closesocket(c);
    if (named(name, 4, "connect")) return do_connect(c);
    if (named(name, 1, "accept")) return do_accept(c);
    if (named(name, 13, "listen")) return do_listen(c);
    if (named(name, 22, "shutdown")) return do_shutdown(c);
    if (named(name, 19, "send")) return do_sendto(c, 0);
    if (named(name, 20, "sendto")) return do_sendto(c, 1);
    if (named(name, 16, "recv")) return do_recvfrom(c, 0);
    if (named(name, 17, "recvfrom")) return do_recvfrom(c, 1);
    if (named(name, 21, "setsockopt")) return do_setsockopt(c);
    if (named(name, 6, "getsockname")) return do_getsockname(c, 0);
    if (named(name, 5, "getpeername")) return do_getsockname(c, 1);
    if (named(name, 10, "ioctlsocket")) return do_ioctlsocket(c);
    if (named(name, 18, "select")) return do_select(c);
    if (named(name, 151, "__WSAFDIsSet")) return do_fdisset(c);
    if (named(name, 52, "gethostbyname")) return do_gethostbyname(c);
    if (named(name, 57, "gethostname")) return do_gethostname(c);
    if (named(name, 11, "inet_addr")) return do_inet_addr(c);
    if (named(name, 12, "inet_ntoa")) return do_inet_ntoa(c);
    if (!strcmp(name, "getaddrinfo")) return do_getaddrinfo(c);
    if (!strcmp(name, "freeaddrinfo")) return do_freeaddrinfo(c);
    if (!strcmp(name, "getnameinfo")) return do_getnameinfo(c);
    if (!strcmp(name, "WSAIoctl")) return do_wsaioctl(c);
    if (!strcmp(name, "WSASend")) return do_wsasendto(c, 0);
    if (!strcmp(name, "WSASendTo")) return do_wsasendto(c, 1);
    if (!strcmp(name, "WSARecv")) return do_wsarecvfrom(c, 0);
    if (!strcmp(name, "WSARecvFrom")) return do_wsarecvfrom(c, 1);
    slog(0, "miss %s", name);
    return fail(c, WSAEAFNOSUPPORT);
}
