#include "mybox64.h"
#include <stdlib.h>
#include <string.h>

static const MemoryRegion *find_region_const(const MyBox64Memory *mem, uint64_t addr, size_t size) {
    if (!mem || size == 0) return NULL;
    uint64_t end = addr + size;
    if (end < addr) return NULL; /* overflow */

    for (size_t i = 0; i < MYBOX64_MAX_REGIONS; i++) {
        const MemoryRegion *r = &mem->regions[i];
        if (!r->active) continue;
        if (addr >= r->base && end <= r->base + r->size) {
            return r;
        }
    }
    return NULL;
}

MyBox64Status mybox64_mem_init(MyBox64Memory *mem, size_t memory_limit) {
    if (!mem) return MYBOX64_ERR_INVALID_ARG;
    memset(mem, 0, sizeof(*mem));
    mem->memory_limit = memory_limit > 0 ? memory_limit : (256ULL * 1024ULL * 1024ULL);
    return MYBOX64_OK;
}

void mybox64_mem_destroy(MyBox64Memory *mem) {
    if (!mem) return;
    for (size_t i = 0; i < MYBOX64_MAX_REGIONS; i++) {
        if (mem->regions[i].active && mem->regions[i].data) {
            free(mem->regions[i].data);
        }
        mem->regions[i].active = false;
        mem->regions[i].data = NULL;
    }
    mem->total_allocated = 0;
}

MyBox64Status mybox64_mem_map(MyBox64Memory *mem, uint64_t base, size_t size, uint32_t perm) {
    if (!mem || size == 0) return MYBOX64_ERR_INVALID_ARG;
    if (base + size < base) return MYBOX64_ERR_INVALID_ARG;
    if (mem->total_allocated + size > mem->memory_limit) return MYBOX64_ERR_OUT_OF_MEMORY;

    /* Check overlap */
    for (size_t i = 0; i < MYBOX64_MAX_REGIONS; i++) {
        const MemoryRegion *r = &mem->regions[i];
        if (!r->active) continue;
        if (base < r->base + r->size && base + size > r->base) {
            return MYBOX64_ERR_MEM_FAULT;
        }
    }

    int slot = -1;
    for (size_t i = 0; i < MYBOX64_MAX_REGIONS; i++) {
        if (!mem->regions[i].active) {
            slot = (int)i;
            break;
        }
    }
    if (slot < 0) return MYBOX64_ERR_OUT_OF_MEMORY;

    uint8_t *buf = (uint8_t *)calloc(1, size);
    if (!buf) return MYBOX64_ERR_OUT_OF_MEMORY;

    mem->regions[slot].base = base;
    mem->regions[slot].size = size;
    mem->regions[slot].perm = perm;
    mem->regions[slot].data = buf;
    mem->regions[slot].active = true;
    mem->total_allocated += size;
    return MYBOX64_OK;
}

MyBox64Status mybox64_mem_unmap(MyBox64Memory *mem, uint64_t base) {
    if (!mem) return MYBOX64_ERR_INVALID_ARG;
    for (size_t i = 0; i < MYBOX64_MAX_REGIONS; i++) {
        MemoryRegion *r = &mem->regions[i];
        if (r->active && r->base == base) {
            free(r->data);
            mem->total_allocated -= r->size;
            memset(r, 0, sizeof(*r));
            return MYBOX64_OK;
        }
    }
    return MYBOX64_ERR_MEM_FAULT;
}

MyBox64Status mybox64_mem_read(const MyBox64Memory *mem, uint64_t addr, void *out, size_t size) {
    if (!mem || !out) return MYBOX64_ERR_INVALID_ARG;
    const MemoryRegion *r = find_region_const(mem, addr, size);
    if (!r) return MYBOX64_ERR_MEM_FAULT;
    if (!(r->perm & MEM_PERM_READ)) return MYBOX64_ERR_MEM_PROT;

    size_t offset = (size_t)(addr - r->base);
    memcpy(out, r->data + offset, size);
    return MYBOX64_OK;
}

MyBox64Status mybox64_mem_write(MyBox64Memory *mem, uint64_t addr, const void *data, size_t size) {
    if (!mem || !data) return MYBOX64_ERR_INVALID_ARG;
    const MemoryRegion *r = find_region_const(mem, addr, size);
    if (!r) return MYBOX64_ERR_MEM_FAULT;
    if (!(r->perm & MEM_PERM_WRITE)) return MYBOX64_ERR_MEM_PROT;

    size_t offset = (size_t)(addr - r->base);
    memcpy(r->data + offset, data, size);
    return MYBOX64_OK;
}

MyBox64Status mybox64_mem_fetch(const MyBox64Memory *mem, uint64_t addr, uint8_t *out, size_t max_len, size_t *fetched) {
    if (!mem || !out || max_len == 0) return MYBOX64_ERR_INVALID_ARG;
    for (size_t i = 0; i < MYBOX64_MAX_REGIONS; i++) {
        const MemoryRegion *r = &mem->regions[i];
        if (!r->active) continue;
        if (addr >= r->base && addr < r->base + r->size) {
            if (!(r->perm & MEM_PERM_EXEC)) return MYBOX64_ERR_MEM_PROT;
            size_t avail = (size_t)((r->base + r->size) - addr);
            size_t n = avail < max_len ? avail : max_len;
            memcpy(out, r->data + (addr - r->base), n);
            if (fetched) *fetched = n;
            return MYBOX64_OK;
        }
    }
    return MYBOX64_ERR_MEM_FAULT;
}

uint64_t mybox64_mem_find_free(const MyBox64Memory *mem, uint64_t hint, size_t size) {
    if (!mem || size == 0) return 0;
    uint64_t candidate = hint > 0 ? hint : 0x10000000ULL;
    size_t aligned = (size + 0xFFFULL) & ~0xFFFULL;

    for (int attempt = 0; attempt < 256; attempt++) {
        bool overlaps = false;
        for (size_t i = 0; i < MYBOX64_MAX_REGIONS; i++) {
            const MemoryRegion *r = &mem->regions[i];
            if (!r->active) continue;
            if (candidate < r->base + r->size && candidate + aligned > r->base) {
                candidate = (r->base + r->size + 0xFFFULL) & ~0xFFFULL;
                overlaps = true;
                break;
            }
        }
        if (!overlaps) return candidate;
    }
    return 0;
}
