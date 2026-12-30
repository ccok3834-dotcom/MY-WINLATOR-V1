#include "mybox64.h"
#include <stdio.h>
#include <string.h>

void mybox64_cache_clear(TranslationCache *cache) {
    if (!cache) return;
    memset(cache, 0, sizeof(*cache));
}

const TranslationCacheEntry *mybox64_cache_lookup(TranslationCache *cache, uint64_t rip) {
    if (!cache) return NULL;
    size_t idx = (size_t)(rip % MYBOX64_CACHE_SIZE);
    const TranslationCacheEntry *e = &cache->entries[idx];
    if (e->valid && e->rip == rip) {
        cache->hits++;
        return e;
    }
    cache->misses++;
    return NULL;
}

void mybox64_cache_insert(TranslationCache *cache, uint64_t rip, const DecodedInstr *decoded, const Arm64Block *arm64) {
    if (!cache || !decoded) return;
    size_t idx = (size_t)(rip % MYBOX64_CACHE_SIZE);
    TranslationCacheEntry *e = &cache->entries[idx];
    e->valid = true;
    e->rip = rip;
    e->decoded = *decoded;
    if (arm64) e->arm64 = *arm64;
    else memset(&e->arm64, 0, sizeof(e->arm64));
    cache->inserts++;
}

void mybox64_cpu_dump_regs(const MyBox64Cpu *cpu, char *buf, size_t buf_size) {
    if (!cpu || !buf || buf_size == 0) return;
    snprintf(buf, buf_size,
        "RIP=%016llx RFLAGS=%08llx | RAX=%016llx RBX=%016llx RCX=%016llx RDX=%016llx RSP=%016llx RBP=%016llx",
        (unsigned long long)cpu->regs.rip,
        (unsigned long long)cpu->regs.rflags,
        (unsigned long long)cpu->regs.gpr[REG_RAX],
        (unsigned long long)cpu->regs.gpr[REG_RBX],
        (unsigned long long)cpu->regs.gpr[REG_RCX],
        (unsigned long long)cpu->regs.gpr[REG_RDX],
        (unsigned long long)cpu->regs.gpr[REG_RSP],
        (unsigned long long)cpu->regs.gpr[REG_RBP]);
}

MyBox64Status mybox64_cpu_init(MyBox64Cpu *cpu, size_t memory_limit, uint64_t stack_base, size_t stack_size) {
    if (!cpu || stack_size == 0) return MYBOX64_ERR_INVALID_ARG;
    memset(cpu, 0, sizeof(*cpu));
    mybox64_regs_reset(&cpu->regs);
    mybox64_cache_clear(&cpu->cache);

    MyBox64Status st = mybox64_mem_init(&cpu->mem, memory_limit);
    if (st != MYBOX64_OK) return st;

    st = mybox64_mem_map(&cpu->mem, stack_base, stack_size, MEM_PERM_RW);
    if (st != MYBOX64_OK) {
        mybox64_mem_destroy(&cpu->mem);
        return st;
    }

    cpu->stack_base = stack_base;
    cpu->stack_size = stack_size;
    cpu->regs.gpr[REG_RSP] = stack_base + stack_size;
    cpu->regs.gpr[REG_RBP] = cpu->regs.gpr[REG_RSP];
    cpu->last_status = MYBOX64_OK;
    return MYBOX64_OK;
}

void mybox64_cpu_destroy(MyBox64Cpu *cpu) {
    if (!cpu) return;
    mybox64_mem_destroy(&cpu->mem);
    mybox64_cache_clear(&cpu->cache);
    cpu->halted = true;
}

MyBox64Status mybox64_cpu_load_code(MyBox64Cpu *cpu, uint64_t base, const uint8_t *code, size_t size) {
    if (!cpu || !code || size == 0) return MYBOX64_ERR_INVALID_ARG;
    size_t map_size = (size + 0xFFFULL) & ~0xFFFULL;
    MyBox64Status st = mybox64_mem_map(&cpu->mem, base, map_size, MEM_PERM_RWX);
    if (st != MYBOX64_OK) return st;

    st = mybox64_mem_write(&cpu->mem, base, code, size);
    if (st != MYBOX64_OK) return st;

    mybox64_cache_clear(&cpu->cache);
    cpu->regs.rip = base;
    cpu->halted = false;
    return MYBOX64_OK;
}

MyBox64Status mybox64_cpu_step(MyBox64Cpu *cpu, DecodedInstr *out_instr) {
    if (!cpu) return MYBOX64_ERR_INVALID_ARG;
    if (cpu->halted) return MYBOX64_ERR_HALTED;

    DecodedInstr instr;
    const TranslationCacheEntry *cached = mybox64_cache_lookup(&cpu->cache, cpu->regs.rip);
    if (cached) {
        instr = cached->decoded;
    } else {
        uint8_t buf[15] = {0};
        size_t fetched = 0;
        MyBox64Status st = mybox64_mem_fetch(&cpu->mem, cpu->regs.rip, buf, sizeof(buf), &fetched);
        if (st != MYBOX64_OK) {
            snprintf(cpu->last_error, sizeof(cpu->last_error),
                     "Fetch fault at RIP=0x%llx (status=%d)", (unsigned long long)cpu->regs.rip, st);
            cpu->last_status = st;
            return st;
        }

        st = mybox64_decode(buf, fetched, &instr);
        if (st != MYBOX64_OK) {
            snprintf(cpu->last_error, sizeof(cpu->last_error),
                     "Decode error at RIP=0x%llx: %s", (unsigned long long)cpu->regs.rip, instr.error_msg);
            cpu->last_status = st;
            return st;
        }

        Arm64Block a64;
        mybox64_translate_to_arm64(&instr, &a64);
        mybox64_cache_insert(&cpu->cache, cpu->regs.rip, &instr, &a64);
    }

    if (out_instr) *out_instr = instr;

    MyBox64Status st = mybox64_exec_instr(cpu, &instr);
    cpu->last_status = st;
    return st;
}

MyBox64Status mybox64_cpu_run(MyBox64Cpu *cpu, uint64_t max_steps) {
    if (!cpu) return MYBOX64_ERR_INVALID_ARG;
    for (uint64_t i = 0; i < max_steps; i++) {
        MyBox64Status st = mybox64_cpu_step(cpu, NULL);
        if (st == MYBOX64_ERR_HALTED) return MYBOX64_OK;
        if (st != MYBOX64_OK) return st;
    }
    return MYBOX64_OK;
}
