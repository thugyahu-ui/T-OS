#ifndef TOS_IPC_H
#define TOS_IPC_H

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifdef __cplusplus
#include <atomic>
#define TOS_ATOMIC_U32 std::atomic<uint32_t>
#define TOS_LOAD_ACQ(x)  (x).load(std::memory_order_acquire)
#define TOS_LOAD_RLX(x)  (x).load(std::memory_order_relaxed)
#define TOS_STORE_REL(x, v) (x).store((v), std::memory_order_release)
#else
#include <stdatomic.h>
#define TOS_ATOMIC_U32 _Atomic uint32_t
#define TOS_LOAD_ACQ(x)  atomic_load_explicit(&(x), memory_order_acquire)
#define TOS_LOAD_RLX(x)  atomic_load_explicit(&(x), memory_order_relaxed)
#define TOS_STORE_REL(x, v) atomic_store_explicit(&(x), (v), memory_order_release)
#endif

#define TOS_IPC_MAGIC 0x544F5349u

#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 0x0001u
#endif

typedef struct {
    uint32_t magic;
    uint32_t capacity;
    uint32_t mask;
    uint32_t _pad0[13];
    TOS_ATOMIC_U32 write_pos;
    uint32_t _pad1[15];
    TOS_ATOMIC_U32 read_pos;
    uint32_t _pad2[15];
    uint8_t  data[];
} TosRingHeader;

typedef struct {
    int fd;
    size_t map_size;
    TosRingHeader* hdr;
} TosIpcChannel;

static inline int tos_ipc_create(TosIpcChannel* ch, uint32_t capacity_pow2) {
    if (!ch || capacity_pow2 < 4096 || (capacity_pow2 & (capacity_pow2 - 1)) != 0) return -1;
    int fd = (int)syscall(SYS_memfd_create, "tos_ipc_ring", MFD_CLOEXEC);
    if (fd < 0) fd = (int)syscall(SYS_memfd_create, "tos_ipc_ring", 0);
    if (fd < 0) return -1;

    size_t total = sizeof(TosRingHeader) + (size_t)capacity_pow2;
    if (ftruncate(fd, (off_t)total) != 0) {
        close(fd);
        return -1;
    }

    void* mem = mmap(NULL, total, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mem == MAP_FAILED) {
        close(fd);
        return -1;
    }

    TosRingHeader* h = (TosRingHeader*)mem;
    memset(mem, 0, sizeof(TosRingHeader));
    h->magic = TOS_IPC_MAGIC;
    h->capacity = capacity_pow2;
    h->mask = capacity_pow2 - 1;

    ch->fd = fd;
    ch->map_size = total;
    ch->hdr = h;
    return 0;
}

static inline int tos_ipc_attach(TosIpcChannel* ch, int fd) {
    if (!ch || fd < 0) return -1;
    off_t sz = lseek(fd, 0, SEEK_END);
    if (sz < (off_t)sizeof(TosRingHeader)) return -1;

    void* mem = mmap(NULL, (size_t)sz, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mem == MAP_FAILED) return -1;

    TosRingHeader* h = (TosRingHeader*)mem;
    uint32_t cap = h->capacity;
    if (h->magic != TOS_IPC_MAGIC ||
        cap < 4096 ||
        (cap & (cap - 1)) != 0 ||
        h->mask != cap - 1 ||
        (size_t)sz < sizeof(TosRingHeader) + (size_t)cap) {
        munmap(mem, (size_t)sz);
        return -1;
    }

    ch->fd = fd;
    ch->map_size = (size_t)sz;
    ch->hdr = h;
    return 0;
}

static inline void tos_ipc_close(TosIpcChannel* ch, int close_fd) {
    if (!ch) return;
    if (ch->hdr && ch->map_size > 0) {
        munmap(ch->hdr, ch->map_size);
        ch->hdr = NULL;
    }
    ch->map_size = 0;
    if (close_fd && ch->fd >= 0) {
        close(ch->fd);
        ch->fd = -1;
    }
}

static inline uint32_t tos_ipc_available_read(const TosIpcChannel* ch) {
    if (!ch || !ch->hdr) return 0;
    const TosRingHeader* h = ch->hdr;
    uint32_t used = TOS_LOAD_ACQ(h->write_pos) - TOS_LOAD_RLX(h->read_pos);
    return (used > h->capacity) ? h->capacity : used;
}

static inline uint32_t tos_ipc_available_write(const TosIpcChannel* ch) {
    if (!ch || !ch->hdr) return 0;
    const TosRingHeader* h = ch->hdr;
    uint32_t used = TOS_LOAD_RLX(h->write_pos) - TOS_LOAD_ACQ(h->read_pos);
    return (used >= h->capacity) ? 0 : (h->capacity - used);
}

static inline uint32_t tos_ipc_write(TosIpcChannel* ch, const void* src, uint32_t len) {
    if (!ch || !ch->hdr || !src || len == 0) return 0;
    TosRingHeader* h = ch->hdr;
    uint32_t w = TOS_LOAD_RLX(h->write_pos);
    uint32_t r = TOS_LOAD_ACQ(h->read_pos);
    uint32_t used = w - r;
    if (used >= h->capacity) return 0;
    uint32_t avail = h->capacity - used;
    if (len > avail) return 0;

    uint32_t offset = w & h->mask;
    uint32_t first = h->capacity - offset;
    if (first > len) first = len;
    memcpy(h->data + offset, src, first);
    if (len > first) {
        memcpy(h->data, (const uint8_t*)src + first, len - first);
    }
    TOS_STORE_REL(h->write_pos, w + len);
    return len;
}

static inline uint32_t tos_ipc_read(TosIpcChannel* ch, void* dst, uint32_t max_len) {
    if (!ch || !ch->hdr || !dst || max_len == 0) return 0;
    TosRingHeader* h = ch->hdr;
    uint32_t r = TOS_LOAD_RLX(h->read_pos);
    uint32_t w = TOS_LOAD_ACQ(h->write_pos);
    uint32_t used = w - r;
    if (used == 0) return 0;
    if (used > h->capacity) used = h->capacity;
    uint32_t to_read = (max_len < used) ? max_len : used;

    uint32_t offset = r & h->mask;
    uint32_t first = h->capacity - offset;
    if (first > to_read) first = to_read;
    memcpy(dst, h->data + offset, first);
    if (to_read > first) {
        memcpy((uint8_t*)dst + first, h->data, to_read - first);
    }
    TOS_STORE_REL(h->read_pos, r + to_read);
    return to_read;
}

#endif
