#ifndef MYBOX64_H
#define MYBOX64_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* x86_64 General Purpose Register indices */
typedef enum {
    REG_RAX = 0,
    REG_RCX = 1,
    REG_RDX = 2,
    REG_RBX = 3,
    REG_RSP = 4,
    REG_RBP = 5,
    REG_RSI = 6,
    REG_RDI = 7,
    REG_R8  = 8,
    REG_R9  = 9,
    REG_R10 = 10,
    REG_R11 = 11,
    REG_R12 = 12,
    REG_R13 = 13,
    REG_R14 = 14,
    REG_R15 = 15,
    REG_COUNT = 16
} X64Reg;

/* RFLAGS bit masks */
#define RFLAG_CF (1ULL << 0)
#define RFLAG_PF (1ULL << 2)
#define RFLAG_AF (1ULL << 4)
#define RFLAG_ZF (1ULL << 6)
#define RFLAG_SF (1ULL << 7)
#define RFLAG_IF (1ULL << 9)
#define RFLAG_DF (1ULL << 10)
#define RFLAG_OF (1ULL << 11)

/* Memory permission flags */
#define MEM_PERM_NONE  0x00u
#define MEM_PERM_READ  0x01u
#define MEM_PERM_WRITE 0x02u
#define MEM_PERM_EXEC  0x04u
#define MEM_PERM_RW    (MEM_PERM_READ | MEM_PERM_WRITE)
#define MEM_PERM_RWX   (MEM_PERM_READ | MEM_PERM_WRITE | MEM_PERM_EXEC)

/* Error / status codes */
typedef enum {
    MYBOX64_OK = 0,
    MYBOX64_ERR_INVALID_ARG = -1,
    MYBOX64_ERR_OUT_OF_MEMORY = -2,
    MYBOX64_ERR_MEM_FAULT = -3,
    MYBOX64_ERR_MEM_PROT = -4,
    MYBOX64_ERR_UNSUPPORTED_OP = -5,
    MYBOX64_ERR_DECODE = -6,
    MYBOX64_ERR_STACK_OVERFLOW = -7,
    MYBOX64_ERR_STACK_UNDERFLOW = -8,
    MYBOX64_ERR_HALTED = 1,
    MYBOX64_ERR_BREAKPOINT = 2,
    MYBOX64_ERR_SYSCALL = 3
} MyBox64Status;

/* Supported instruction opcodes (Phase 1 + Phase 2) */
typedef enum {
    OP_INVALID = 0,
    OP_NOP,
    OP_MOV,
    OP_MOVZX,
    OP_MOVSX,
    OP_LEA,
    OP_XCHG,
    OP_ADD,
    OP_SUB,
    OP_XOR,
    OP_AND,
    OP_OR,
    OP_CMP,
    OP_TEST,
    OP_INC,
    OP_DEC,
    OP_NEG,
    OP_NOT,
    OP_SHL,
    OP_SHR,
    OP_SAR,
    OP_IMUL,
    OP_PUSH,
    OP_POP,
    OP_JMP,
    OP_JE,
    OP_JNE,
    OP_JB,
    OP_JAE,
    OP_JBE,
    OP_JA,
    OP_JL,
    OP_JGE,
    OP_JLE,
    OP_JG,
    OP_CALL,
    OP_RET,
    OP_SYSCALL,
    OP_HLT,
    OP_INT3
} MyBox64Op;

/* Operand types */
typedef enum {
    OPND_NONE = 0,
    OPND_REG,
    OPND_MEM_REG,      /* [reg + disp] */
    OPND_IMM,
    OPND_REL
} OperandType;

typedef struct {
    OperandType type;
    uint8_t size_bits; /* 8, 16, 32, or 64 */
    X64Reg reg;
    int64_t disp;
    uint64_t imm;
    int64_t rel;
    bool high_byte_reg; /* AH, CH, DH, BH when no REX */
} DecodedOperand;

typedef struct {
    MyBox64Op op;
    uint8_t length;
    uint8_t operand_size; /* 8, 16, 32, or 64 */
    uint8_t raw[15];
    bool has_rex;
    uint8_t rex;
    DecodedOperand dst;
    DecodedOperand src;
    char error_msg[96];
} DecodedInstr;

/* Memory block */
typedef struct {
    uint64_t base;
    size_t size;
    uint32_t perm;
    uint8_t *data;
    bool active;
} MemoryRegion;

#define MYBOX64_MAX_REGIONS 64

typedef struct {
    MemoryRegion regions[MYBOX64_MAX_REGIONS];
    size_t total_allocated;
    size_t memory_limit;
} MyBox64Memory;

/* Register state */
typedef struct {
    uint64_t gpr[REG_COUNT];
    uint64_t rip;
    uint64_t rflags;
} MyBox64Regs;

/* ARM64 Translation buffer */
#define MYBOX64_MAX_A64_WORDS 256

typedef struct {
    uint32_t code[MYBOX64_MAX_A64_WORDS];
    size_t word_count;
    char disasm[512];
} Arm64Block;

/* Instruction Translation Cache (Phase 2) */
#define MYBOX64_CACHE_SIZE 128

typedef struct {
    bool valid;
    uint64_t rip;
    DecodedInstr decoded;
    Arm64Block arm64;
} TranslationCacheEntry;

typedef struct {
    TranslationCacheEntry entries[MYBOX64_CACHE_SIZE];
    uint64_t hits;
    uint64_t misses;
    uint64_t inserts;
} TranslationCache;

/* Main CPU Context */
typedef struct {
    MyBox64Regs regs;
    MyBox64Memory mem;
    TranslationCache cache;
    uint64_t stack_base;
    size_t stack_size;
    bool halted;
    uint64_t instructions_executed;
    uint64_t syscalls_trapped;
    MyBox64Status last_status;
    char last_error[160];
} MyBox64Cpu;

/* registers.c */
void mybox64_regs_reset(MyBox64Regs *regs);
uint64_t mybox64_reg_read(const MyBox64Regs *regs, X64Reg reg, uint8_t size_bits, bool high_byte);
void mybox64_reg_write(MyBox64Regs *regs, X64Reg reg, uint64_t value, uint8_t size_bits, bool high_byte);
const char *mybox64_reg_name(X64Reg reg, uint8_t size_bits, bool high_byte);
void mybox64_update_flags_logic(MyBox64Regs *regs, uint64_t result, uint8_t size_bits);
void mybox64_update_flags_add(MyBox64Regs *regs, uint64_t a, uint64_t b, uint64_t result, uint8_t size_bits);
void mybox64_update_flags_sub(MyBox64Regs *regs, uint64_t a, uint64_t b, uint64_t result, uint8_t size_bits);

/* memory.c */
MyBox64Status mybox64_mem_init(MyBox64Memory *mem, size_t memory_limit);
void mybox64_mem_destroy(MyBox64Memory *mem);
MyBox64Status mybox64_mem_map(MyBox64Memory *mem, uint64_t base, size_t size, uint32_t perm);
MyBox64Status mybox64_mem_unmap(MyBox64Memory *mem, uint64_t base);
MyBox64Status mybox64_mem_read(const MyBox64Memory *mem, uint64_t addr, void *out, size_t size);
MyBox64Status mybox64_mem_write(MyBox64Memory *mem, uint64_t addr, const void *data, size_t size);
MyBox64Status mybox64_mem_fetch(const MyBox64Memory *mem, uint64_t addr, uint8_t *out, size_t max_len, size_t *fetched);
uint64_t mybox64_mem_find_free(const MyBox64Memory *mem, uint64_t hint, size_t size);

/* decoder.c */
MyBox64Status mybox64_decode(const uint8_t *bytes, size_t avail, DecodedInstr *out);
const char *mybox64_op_name(MyBox64Op op);
void mybox64_format_instr(const DecodedInstr *instr, char *buf, size_t buf_size);

/* translator.c */
MyBox64Status mybox64_translate_to_arm64(const DecodedInstr *instr, Arm64Block *block);

/* executor.c */
MyBox64Status mybox64_exec_instr(MyBox64Cpu *cpu, const DecodedInstr *instr);

/* cpu.c */
MyBox64Status mybox64_cpu_init(MyBox64Cpu *cpu, size_t memory_limit, uint64_t stack_base, size_t stack_size);
void mybox64_cpu_destroy(MyBox64Cpu *cpu);
MyBox64Status mybox64_cpu_load_code(MyBox64Cpu *cpu, uint64_t base, const uint8_t *code, size_t size);
MyBox64Status mybox64_cpu_step(MyBox64Cpu *cpu, DecodedInstr *out_instr);
MyBox64Status mybox64_cpu_run(MyBox64Cpu *cpu, uint64_t max_steps);
void mybox64_cache_clear(TranslationCache *cache);
const TranslationCacheEntry *mybox64_cache_lookup(TranslationCache *cache, uint64_t rip);
void mybox64_cache_insert(TranslationCache *cache, uint64_t rip, const DecodedInstr *decoded, const Arm64Block *arm64);
void mybox64_cpu_dump_regs(const MyBox64Cpu *cpu, char *buf, size_t buf_size);

#ifdef __cplusplus
}
#endif

#endif /* MYBOX64_H */
