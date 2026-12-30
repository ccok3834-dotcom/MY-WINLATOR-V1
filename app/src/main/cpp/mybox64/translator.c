#include "mybox64.h"
#include <stdio.h>
#include <string.h>

/*
 * Phase 2 ARM64 (AArch64) instruction word encoder.
 * Guest x86_64 registers 0..15 map to host AArch64 X0..X15.
 * X16 is reserved as scratch for immediates.
 */

static inline uint32_t a64_nop(void) { return 0xD503201Fu; }
static inline uint32_t a64_ret(uint8_t rn) { return 0xD65F0000u | ((uint32_t)(rn & 31u) << 5); }
static inline uint32_t a64_movz64(uint8_t rd, uint16_t imm16, uint8_t shift_idx) {
    return 0xD2800000u | ((uint32_t)(shift_idx & 3u) << 21) | ((uint32_t)imm16 << 5) | (rd & 31u);
}
static inline uint32_t a64_movk64(uint8_t rd, uint16_t imm16, uint8_t shift_idx) {
    return 0xF2800000u | ((uint32_t)(shift_idx & 3u) << 21) | ((uint32_t)imm16 << 5) | (rd & 31u);
}
static inline uint32_t a64_orr64_reg(uint8_t rd, uint8_t rn, uint8_t rm) {
    return 0xAA000000u | ((uint32_t)(rm & 31u) << 16) | ((uint32_t)(rn & 31u) << 5) | (rd & 31u);
}
static inline uint32_t a64_orn64_reg(uint8_t rd, uint8_t rn, uint8_t rm) {
    return 0xAA200000u | ((uint32_t)(rm & 31u) << 16) | ((uint32_t)(rn & 31u) << 5) | (rd & 31u);
}
static inline uint32_t a64_add64_reg(uint8_t rd, uint8_t rn, uint8_t rm) {
    return 0x8B000000u | ((uint32_t)(rm & 31u) << 16) | ((uint32_t)(rn & 31u) << 5) | (rd & 31u);
}
static inline uint32_t a64_sub64_reg(uint8_t rd, uint8_t rn, uint8_t rm) {
    return 0xCB000000u | ((uint32_t)(rm & 31u) << 16) | ((uint32_t)(rn & 31u) << 5) | (rd & 31u);
}
static inline uint32_t a64_subs64_reg(uint8_t rd, uint8_t rn, uint8_t rm) {
    return 0xEB000000u | ((uint32_t)(rm & 31u) << 16) | ((uint32_t)(rn & 31u) << 5) | (rd & 31u);
}
static inline uint32_t a64_and64_reg(uint8_t rd, uint8_t rn, uint8_t rm) {
    return 0x8A000000u | ((uint32_t)(rm & 31u) << 16) | ((uint32_t)(rn & 31u) << 5) | (rd & 31u);
}
static inline uint32_t a64_ands64_reg(uint8_t rd, uint8_t rn, uint8_t rm) {
    return 0xEA000000u | ((uint32_t)(rm & 31u) << 16) | ((uint32_t)(rn & 31u) << 5) | (rd & 31u);
}
static inline uint32_t a64_eor64_reg(uint8_t rd, uint8_t rn, uint8_t rm) {
    return 0xCA000000u | ((uint32_t)(rm & 31u) << 16) | ((uint32_t)(rn & 31u) << 5) | (rd & 31u);
}
static inline uint32_t a64_mul64_reg(uint8_t rd, uint8_t rn, uint8_t rm) {
    /* MADD Xd, Xn, Xm, XZR */
    return 0x9B007C00u | ((uint32_t)(rm & 31u) << 16) | ((uint32_t)(rn & 31u) << 5) | (rd & 31u);
}
static inline uint32_t a64_lslv64(uint8_t rd, uint8_t rn, uint8_t rm) {
    return 0x9AC02000u | ((uint32_t)(rm & 31u) << 16) | ((uint32_t)(rn & 31u) << 5) | (rd & 31u);
}
static inline uint32_t a64_lsrv64(uint8_t rd, uint8_t rn, uint8_t rm) {
    return 0x9AC02400u | ((uint32_t)(rm & 31u) << 16) | ((uint32_t)(rn & 31u) << 5) | (rd & 31u);
}
static inline uint32_t a64_asrv64(uint8_t rd, uint8_t rn, uint8_t rm) {
    return 0x9AC02800u | ((uint32_t)(rm & 31u) << 16) | ((uint32_t)(rn & 31u) << 5) | (rd & 31u);
}
static inline uint32_t a64_add64_imm(uint8_t rd, uint8_t rn, uint16_t imm12) {
    return 0x91000000u | ((uint32_t)(imm12 & 0xFFFu) << 10) | ((uint32_t)(rn & 31u) << 5) | (rd & 31u);
}
static inline uint32_t a64_sub64_imm(uint8_t rd, uint8_t rn, uint16_t imm12) {
    return 0xD1000000u | ((uint32_t)(imm12 & 0xFFFu) << 10) | ((uint32_t)(rn & 31u) << 5) | (rd & 31u);
}
static inline uint32_t a64_str64_pre(uint8_t rt, uint8_t rn, int16_t imm9) {
    return 0xF8000C00u | (((uint32_t)imm9 & 0x1FFu) << 12) | ((uint32_t)(rn & 31u) << 5) | (rt & 31u);
}
static inline uint32_t a64_ldr64_post(uint8_t rt, uint8_t rn, int16_t imm9) {
    return 0xF8400400u | (((uint32_t)imm9 & 0x1FFu) << 12) | ((uint32_t)(rn & 31u) << 5) | (rt & 31u);
}
static inline uint32_t a64_b(int32_t imm26_words) {
    return 0x14000000u | ((uint32_t)imm26_words & 0x03FFFFFFu);
}
static inline uint32_t a64_b_cond(int32_t imm19_words, uint8_t cond) {
    return 0x54000000u | (((uint32_t)imm19_words & 0x7FFFFu) << 5) | (cond & 0xFu);
}

static bool emit_word(Arm64Block *block, uint32_t word) {
    if (block->word_count >= MYBOX64_MAX_A64_WORDS) return false;
    block->code[block->word_count++] = word;
    return true;
}

static void emit_load_imm64(Arm64Block *block, uint8_t rd, uint64_t imm) {
    emit_word(block, a64_movz64(rd, (uint16_t)(imm & 0xFFFFu), 0));
    if ((imm >> 16) & 0xFFFFu) emit_word(block, a64_movk64(rd, (uint16_t)((imm >> 16) & 0xFFFFu), 1));
    if ((imm >> 32) & 0xFFFFu) emit_word(block, a64_movk64(rd, (uint16_t)((imm >> 32) & 0xFFFFu), 2));
    if ((imm >> 48) & 0xFFFFu) emit_word(block, a64_movk64(rd, (uint16_t)((imm >> 48) & 0xFFFFu), 3));
}

MyBox64Status mybox64_translate_to_arm64(const DecodedInstr *instr, Arm64Block *block) {
    if (!instr || !block) return MYBOX64_ERR_INVALID_ARG;
    block->word_count = 0;
    block->disasm[0] = '\0';

    const uint8_t SCRATCH = 16;
    uint8_t rd = (uint8_t)instr->dst.reg;
    uint8_t rs = (uint8_t)instr->src.reg;

    switch (instr->op) {
        case OP_NOP:
            emit_word(block, a64_nop());
            snprintf(block->disasm, sizeof(block->disasm), "nop");
            return MYBOX64_OK;

        case OP_RET:
            emit_word(block, a64_ldr64_post(30, REG_RSP, 8));
            emit_word(block, a64_ret(30));
            snprintf(block->disasm, sizeof(block->disasm), "ldr x30, [x4], #8; ret x30");
            return MYBOX64_OK;

        case OP_PUSH:
            if (instr->src.type == OPND_REG) {
                emit_word(block, a64_str64_pre(rs, REG_RSP, -8));
                snprintf(block->disasm, sizeof(block->disasm), "str x%u, [x4, #-8]!", rs);
                return MYBOX64_OK;
            }
            return MYBOX64_ERR_UNSUPPORTED_OP;

        case OP_POP:
            if (instr->dst.type == OPND_REG) {
                emit_word(block, a64_ldr64_post(rd, REG_RSP, 8));
                snprintf(block->disasm, sizeof(block->disasm), "ldr x%u, [x4], #8", rd);
                return MYBOX64_OK;
            }
            return MYBOX64_ERR_UNSUPPORTED_OP;

        case OP_INC:
            if (instr->dst.type == OPND_REG) {
                emit_word(block, a64_add64_imm(rd, rd, 1));
                snprintf(block->disasm, sizeof(block->disasm), "add x%u, x%u, #1", rd, rd);
                return MYBOX64_OK;
            }
            return MYBOX64_ERR_UNSUPPORTED_OP;

        case OP_DEC:
            if (instr->dst.type == OPND_REG) {
                emit_word(block, a64_sub64_imm(rd, rd, 1));
                snprintf(block->disasm, sizeof(block->disasm), "sub x%u, x%u, #1", rd, rd);
                return MYBOX64_OK;
            }
            return MYBOX64_ERR_UNSUPPORTED_OP;

        case OP_NOT:
            if (instr->dst.type == OPND_REG) {
                emit_word(block, a64_orn64_reg(rd, 31, rd)); /* MVN Xd, Xd */
                snprintf(block->disasm, sizeof(block->disasm), "mvn x%u, x%u", rd, rd);
                return MYBOX64_OK;
            }
            return MYBOX64_ERR_UNSUPPORTED_OP;

        case OP_NEG:
            if (instr->dst.type == OPND_REG) {
                emit_word(block, a64_sub64_reg(rd, 31, rd)); /* NEG Xd, Xd */
                snprintf(block->disasm, sizeof(block->disasm), "neg x%u, x%u", rd, rd);
                return MYBOX64_OK;
            }
            return MYBOX64_ERR_UNSUPPORTED_OP;

        case OP_MOV:
            if (instr->dst.type == OPND_REG && instr->src.type == OPND_IMM) {
                emit_load_imm64(block, rd, instr->src.imm);
                snprintf(block->disasm, sizeof(block->disasm), "movz/movk x%u, #0x%llx",
                         rd, (unsigned long long)instr->src.imm);
                return MYBOX64_OK;
            }
            if (instr->dst.type == OPND_REG && instr->src.type == OPND_REG) {
                emit_word(block, a64_orr64_reg(rd, 31, rs));
                snprintf(block->disasm, sizeof(block->disasm), "mov x%u, x%u", rd, rs);
                return MYBOX64_OK;
            }
            return MYBOX64_ERR_UNSUPPORTED_OP;

        case OP_ADD:
        case OP_SUB:
        case OP_AND:
        case OP_OR:
        case OP_XOR:
        case OP_CMP:
        case OP_TEST:
        case OP_IMUL:
        case OP_SHL:
        case OP_SHR:
        case OP_SAR: {
            if (instr->dst.type != OPND_REG) return MYBOX64_ERR_UNSUPPORTED_OP;
            uint8_t rhs_reg = rs;
            if (instr->src.type == OPND_IMM) {
                emit_load_imm64(block, SCRATCH, instr->src.imm);
                rhs_reg = SCRATCH;
            } else if (instr->src.type != OPND_REG) {
                return MYBOX64_ERR_UNSUPPORTED_OP;
            }
            const char *mn = "alu";
            if (instr->op == OP_ADD)  { emit_word(block, a64_add64_reg(rd, rd, rhs_reg)); mn = "add"; }
            if (instr->op == OP_SUB)  { emit_word(block, a64_sub64_reg(rd, rd, rhs_reg)); mn = "sub"; }
            if (instr->op == OP_AND)  { emit_word(block, a64_and64_reg(rd, rd, rhs_reg)); mn = "and"; }
            if (instr->op == OP_OR)   { emit_word(block, a64_orr64_reg(rd, rd, rhs_reg)); mn = "orr"; }
            if (instr->op == OP_XOR)  { emit_word(block, a64_eor64_reg(rd, rd, rhs_reg)); mn = "eor"; }
            if (instr->op == OP_CMP)  { emit_word(block, a64_subs64_reg(31, rd, rhs_reg)); mn = "cmp"; }
            if (instr->op == OP_TEST) { emit_word(block, a64_ands64_reg(31, rd, rhs_reg)); mn = "tst"; }
            if (instr->op == OP_IMUL) { emit_word(block, a64_mul64_reg(rd, rd, rhs_reg)); mn = "mul"; }
            if (instr->op == OP_SHL)  { emit_word(block, a64_lslv64(rd, rd, rhs_reg)); mn = "lslv"; }
            if (instr->op == OP_SHR)  { emit_word(block, a64_lsrv64(rd, rd, rhs_reg)); mn = "lsrv"; }
            if (instr->op == OP_SAR)  { emit_word(block, a64_asrv64(rd, rd, rhs_reg)); mn = "asrv"; }
            snprintf(block->disasm, sizeof(block->disasm), "%s x%u, x%u", mn, rd, rhs_reg);
            return MYBOX64_OK;
        }

        case OP_JMP:
            emit_word(block, a64_b((int32_t)instr->dst.rel));
            snprintf(block->disasm, sizeof(block->disasm), "b #%lld", (long long)instr->dst.rel);
            return MYBOX64_OK;

        case OP_JE:  emit_word(block, a64_b_cond((int32_t)instr->dst.rel, 0x0)); snprintf(block->disasm, sizeof(block->disasm), "b.eq #%lld", (long long)instr->dst.rel); return MYBOX64_OK;
        case OP_JNE: emit_word(block, a64_b_cond((int32_t)instr->dst.rel, 0x1)); snprintf(block->disasm, sizeof(block->disasm), "b.ne #%lld", (long long)instr->dst.rel); return MYBOX64_OK;
        case OP_JAE: emit_word(block, a64_b_cond((int32_t)instr->dst.rel, 0x2)); snprintf(block->disasm, sizeof(block->disasm), "b.cs #%lld", (long long)instr->dst.rel); return MYBOX64_OK;
        case OP_JB:  emit_word(block, a64_b_cond((int32_t)instr->dst.rel, 0x3)); snprintf(block->disasm, sizeof(block->disasm), "b.cc #%lld", (long long)instr->dst.rel); return MYBOX64_OK;
        case OP_JA:  emit_word(block, a64_b_cond((int32_t)instr->dst.rel, 0x8)); snprintf(block->disasm, sizeof(block->disasm), "b.hi #%lld", (long long)instr->dst.rel); return MYBOX64_OK;
        case OP_JBE: emit_word(block, a64_b_cond((int32_t)instr->dst.rel, 0x9)); snprintf(block->disasm, sizeof(block->disasm), "b.ls #%lld", (long long)instr->dst.rel); return MYBOX64_OK;
        case OP_JGE: emit_word(block, a64_b_cond((int32_t)instr->dst.rel, 0xA)); snprintf(block->disasm, sizeof(block->disasm), "b.ge #%lld", (long long)instr->dst.rel); return MYBOX64_OK;
        case OP_JL:  emit_word(block, a64_b_cond((int32_t)instr->dst.rel, 0xB)); snprintf(block->disasm, sizeof(block->disasm), "b.lt #%lld", (long long)instr->dst.rel); return MYBOX64_OK;
        case OP_JG:  emit_word(block, a64_b_cond((int32_t)instr->dst.rel, 0xC)); snprintf(block->disasm, sizeof(block->disasm), "b.gt #%lld", (long long)instr->dst.rel); return MYBOX64_OK;
        case OP_JLE: emit_word(block, a64_b_cond((int32_t)instr->dst.rel, 0xD)); snprintf(block->disasm, sizeof(block->disasm), "b.le #%lld", (long long)instr->dst.rel); return MYBOX64_OK;

        default:
            return MYBOX64_ERR_UNSUPPORTED_OP;
    }
}
