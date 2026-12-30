#include "mybox64.h"
#include <string.h>

static uint64_t mask_for_size(uint8_t size_bits) {
    switch (size_bits) {
        case 8:  return 0xFFULL;
        case 16: return 0xFFFFULL;
        case 32: return 0xFFFFFFFFULL;
        default: return 0xFFFFFFFFFFFFFFFFULL;
    }
}

static uint64_t sign_bit_for_size(uint8_t size_bits) {
    switch (size_bits) {
        case 8:  return 1ULL << 7;
        case 16: return 1ULL << 15;
        case 32: return 1ULL << 31;
        default: return 1ULL << 63;
    }
}

static bool calc_parity(uint8_t low_byte) {
    int ones = 0;
    for (int i = 0; i < 8; i++) {
        ones += (low_byte >> i) & 1;
    }
    return (ones % 2) == 0;
}

void mybox64_regs_reset(MyBox64Regs *regs) {
    if (!regs) return;
    memset(regs, 0, sizeof(*regs));
    regs->rflags = 0x202ULL; /* Reserved bit 1 + IF */
}

uint64_t mybox64_reg_read(const MyBox64Regs *regs, X64Reg reg, uint8_t size_bits, bool high_byte) {
    if (!regs || reg >= REG_COUNT) return 0;
    if (size_bits == 8 && high_byte && reg >= REG_RSP && reg <= REG_RDI) {
        /* AH/CH/DH/BH map to bits 8..15 of RAX/RCX/RDX/RBX */
        return (regs->gpr[reg - 4] >> 8) & 0xFFULL;
    }
    return regs->gpr[reg] & mask_for_size(size_bits);
}

void mybox64_reg_write(MyBox64Regs *regs, X64Reg reg, uint64_t value, uint8_t size_bits, bool high_byte) {
    if (!regs || reg >= REG_COUNT) return;
    if (size_bits == 8) {
        if (high_byte && reg >= REG_RSP && reg <= REG_RDI) {
            X64Reg target = (X64Reg)(reg - 4);
            regs->gpr[target] = (regs->gpr[target] & ~0xFF00ULL) | ((value & 0xFFULL) << 8);
        } else {
            regs->gpr[reg] = (regs->gpr[reg] & ~0xFFULL) | (value & 0xFFULL);
        }
    } else if (size_bits == 16) {
        regs->gpr[reg] = (regs->gpr[reg] & ~0xFFFFULL) | (value & 0xFFFFULL);
    } else if (size_bits == 32) {
        /* x86_64 zero-extends 32-bit writes to the full 64-bit register */
        regs->gpr[reg] = value & 0xFFFFFFFFULL;
    } else {
        regs->gpr[reg] = value;
    }
}

const char *mybox64_reg_name(X64Reg reg, uint8_t size_bits, bool high_byte) {
    static const char *names64[16] = {
        "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
        "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15"
    };
    static const char *names32[16] = {
        "eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
        "r8d", "r9d", "r10d","r11d","r12d","r13d","r14d","r15d"
    };
    static const char *names16[16] = {
        "ax",  "cx",  "dx",  "bx",  "sp",  "bp",  "si",  "di",
        "r8w", "r9w", "r10w","r11w","r12w","r13w","r14w","r15w"
    };
    static const char *names8[16] = {
        "al",  "cl",  "dl",  "bl",  "spl", "bpl", "sil", "dil",
        "r8b", "r9b", "r10b","r11b","r12b","r13b","r14b","r15b"
    };
    static const char *names8h[4] = { "ah", "ch", "dh", "bh" };

    if (reg >= REG_COUNT) return "inv";
    if (size_bits == 8 && high_byte && reg >= REG_RSP && reg <= REG_RDI) {
        return names8h[reg - 4];
    }
    switch (size_bits) {
        case 8:  return names8[reg];
        case 16: return names16[reg];
        case 32: return names32[reg];
        default: return names64[reg];
    }
}

void mybox64_update_flags_logic(MyBox64Regs *regs, uint64_t result, uint8_t size_bits) {
    uint64_t mask = mask_for_size(size_bits);
    uint64_t sign = sign_bit_for_size(size_bits);
    uint64_t masked = result & mask;

    regs->rflags &= ~(RFLAG_CF | RFLAG_OF | RFLAG_ZF | RFLAG_SF | RFLAG_PF | RFLAG_AF);
    if (masked == 0) regs->rflags |= RFLAG_ZF;
    if (masked & sign) regs->rflags |= RFLAG_SF;
    if (calc_parity((uint8_t)(masked & 0xFFu))) regs->rflags |= RFLAG_PF;
}

void mybox64_update_flags_add(MyBox64Regs *regs, uint64_t a, uint64_t b, uint64_t result, uint8_t size_bits) {
    uint64_t mask = mask_for_size(size_bits);
    uint64_t sign = sign_bit_for_size(size_bits);
    uint64_t ma = a & mask;
    uint64_t mb = b & mask;
    uint64_t mr = result & mask;

    regs->rflags &= ~(RFLAG_CF | RFLAG_OF | RFLAG_ZF | RFLAG_SF | RFLAG_PF | RFLAG_AF);
    if (mr < ma) regs->rflags |= RFLAG_CF;
    if ((~(ma ^ mb) & (ma ^ mr)) & sign) regs->rflags |= RFLAG_OF;
    if (mr == 0) regs->rflags |= RFLAG_ZF;
    if (mr & sign) regs->rflags |= RFLAG_SF;
    if (calc_parity((uint8_t)(mr & 0xFFu))) regs->rflags |= RFLAG_PF;
    if (((ma ^ mb ^ mr) & 0x10ULL) != 0) regs->rflags |= RFLAG_AF;
}

void mybox64_update_flags_sub(MyBox64Regs *regs, uint64_t a, uint64_t b, uint64_t result, uint8_t size_bits) {
    uint64_t mask = mask_for_size(size_bits);
    uint64_t sign = sign_bit_for_size(size_bits);
    uint64_t ma = a & mask;
    uint64_t mb = b & mask;
    uint64_t mr = result & mask;

    regs->rflags &= ~(RFLAG_CF | RFLAG_OF | RFLAG_ZF | RFLAG_SF | RFLAG_PF | RFLAG_AF);
    if (ma < mb) regs->rflags |= RFLAG_CF;
    if (((ma ^ mb) & (ma ^ mr)) & sign) regs->rflags |= RFLAG_OF;
    if (mr == 0) regs->rflags |= RFLAG_ZF;
    if (mr & sign) regs->rflags |= RFLAG_SF;
    if (calc_parity((uint8_t)(mr & 0xFFu))) regs->rflags |= RFLAG_PF;
    if (((ma ^ mb ^ mr) & 0x10ULL) != 0) regs->rflags |= RFLAG_AF;
}
