#include "mybox64.h"
#include <stdio.h>
#include <string.h>

static uint64_t read_le(const uint8_t *p, uint8_t bytes) {
    uint64_t v = 0;
    for (uint8_t i = 0; i < bytes; i++) {
        v |= ((uint64_t)p[i]) << (i * 8u);
    }
    return v;
}

static int64_t sign_extend(uint64_t v, uint8_t bits) {
    uint64_t shift = 64u - bits;
    return (int64_t)(v << shift) >> shift;
}

static void decode_modrm_rm(
    const uint8_t *bytes, size_t avail, size_t *pos,
    uint8_t modrm, uint8_t rex_b, uint8_t size_bits, bool has_rex,
    DecodedOperand *rm_out, bool *ok
) {
    uint8_t mod = (modrm >> 6) & 3u;
    uint8_t rm  = (modrm & 7u) | (rex_b ? 8u : 0u);

    if (mod == 3u) {
        rm_out->type = OPND_REG;
        rm_out->reg = (X64Reg)rm;
        rm_out->size_bits = size_bits;
        rm_out->high_byte_reg = (size_bits == 8 && !has_rex && rm >= 4 && rm <= 7);
        *ok = true;
        return;
    }

    if ((modrm & 7u) == 4u) {
        if (*pos >= avail) { *ok = false; return; }
        uint8_t sib = bytes[(*pos)++];
        uint8_t base = (sib & 7u) | (rex_b ? 8u : 0u);
        rm_out->reg = (X64Reg)base;
    } else {
        rm_out->reg = (X64Reg)rm;
    }

    rm_out->type = OPND_MEM_REG;
    rm_out->size_bits = size_bits;
    rm_out->disp = 0;

    if (mod == 1u) {
        if (*pos + 1 > avail) { *ok = false; return; }
        rm_out->disp = sign_extend(read_le(&bytes[*pos], 1), 8);
        *pos += 1;
    } else if (mod == 2u) {
        if (*pos + 4 > avail) { *ok = false; return; }
        rm_out->disp = sign_extend(read_le(&bytes[*pos], 4), 32);
        *pos += 4;
    }
    *ok = true;
}

static MyBox64Op alu_op_from_ext(uint8_t ext) {
    switch (ext & 7u) {
        case 0: return OP_ADD;
        case 1: return OP_OR;
        case 4: return OP_AND;
        case 5: return OP_SUB;
        case 6: return OP_XOR;
        case 7: return OP_CMP;
        default: return OP_INVALID;
    }
}

static MyBox64Op jcc_op_from_byte(uint8_t opcode) {
    switch (opcode) {
        case 0x72: return OP_JB;
        case 0x73: return OP_JAE;
        case 0x74: return OP_JE;
        case 0x75: return OP_JNE;
        case 0x76: return OP_JBE;
        case 0x77: return OP_JA;
        case 0x7C: return OP_JL;
        case 0x7D: return OP_JGE;
        case 0x7E: return OP_JLE;
        case 0x7F: return OP_JG;
        default:   return OP_INVALID;
    }
}

MyBox64Status mybox64_decode(const uint8_t *bytes, size_t avail, DecodedInstr *out) {
    if (!bytes || !out || avail == 0) return MYBOX64_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));

    size_t pos = 0;
    bool prefix_66 = false;
    bool has_rex = false;
    uint8_t rex = 0;

    while (pos < avail && pos < 4) {
        uint8_t b = bytes[pos];
        if (b == 0x66) {
            prefix_66 = true;
            pos++;
        } else if (b >= 0x40 && b <= 0x4F) {
            has_rex = true;
            rex = b;
            pos++;
        } else {
            break;
        }
    }

    if (pos >= avail) {
        snprintf(out->error_msg, sizeof(out->error_msg), "Truncated instruction after prefix");
        return MYBOX64_ERR_DECODE;
    }

    uint8_t rex_w = (rex >> 3) & 1u;
    uint8_t rex_r = (rex >> 2) & 1u;
    uint8_t rex_b = rex & 1u;
    uint8_t op_size = rex_w ? 64 : (prefix_66 ? 16 : 32);
    out->has_rex = has_rex;
    out->rex = rex;
    out->operand_size = op_size;

    uint8_t opcode = bytes[pos++];

    /* Two-byte opcode escape (0x0F ...) */
    if (opcode == 0x0F) {
        if (pos >= avail) {
            snprintf(out->error_msg, sizeof(out->error_msg), "Truncated 0x0F opcode");
            return MYBOX64_ERR_DECODE;
        }
        uint8_t op2 = bytes[pos++];

        /* SYSCALL: 0F 05 */
        if (op2 == 0x05) {
            out->op = OP_SYSCALL;
            out->operand_size = 64;
            out->length = (uint8_t)pos;
            memcpy(out->raw, bytes, out->length);
            return MYBOX64_OK;
        }

        /* IMUL r, r/m: 0F AF */
        if (op2 == 0xAF) {
            if (pos >= avail) return MYBOX64_ERR_DECODE;
            uint8_t modrm = bytes[pos++];
            uint8_t reg_idx = (uint8_t)(((modrm >> 3) & 7u) | (rex_r ? 8u : 0u));
            DecodedOperand rm_op = {0};
            bool ok = false;
            decode_modrm_rm(bytes, avail, &pos, modrm, rex_b, op_size, has_rex, &rm_op, &ok);
            if (!ok) return MYBOX64_ERR_DECODE;
            out->op = OP_IMUL;
            out->operand_size = op_size;
            out->dst.type = OPND_REG;
            out->dst.reg = (X64Reg)reg_idx;
            out->dst.size_bits = op_size;
            out->src = rm_op;
            out->length = (uint8_t)pos;
            memcpy(out->raw, bytes, out->length);
            return MYBOX64_OK;
        }

        /* MOVZX (0F B6 / 0F B7) and MOVSX (0F BE / 0F BF) */
        if (op2 == 0xB6 || op2 == 0xB7 || op2 == 0xBE || op2 == 0xBF) {
            if (pos >= avail) return MYBOX64_ERR_DECODE;
            uint8_t src_sz = (op2 == 0xB6 || op2 == 0xBE) ? 8 : 16;
            uint8_t modrm = bytes[pos++];
            uint8_t reg_idx = (uint8_t)(((modrm >> 3) & 7u) | (rex_r ? 8u : 0u));
            DecodedOperand rm_op = {0};
            bool ok = false;
            decode_modrm_rm(bytes, avail, &pos, modrm, rex_b, src_sz, has_rex, &rm_op, &ok);
            if (!ok) return MYBOX64_ERR_DECODE;
            out->op = (op2 == 0xB6 || op2 == 0xB7) ? OP_MOVZX : OP_MOVSX;
            out->operand_size = op_size;
            out->dst.type = OPND_REG;
            out->dst.reg = (X64Reg)reg_idx;
            out->dst.size_bits = op_size;
            out->src = rm_op;
            out->length = (uint8_t)pos;
            memcpy(out->raw, bytes, out->length);
            return MYBOX64_OK;
        }

        snprintf(out->error_msg, sizeof(out->error_msg), "Unsupported 0x0F opcode: 0x0F 0x%02X", op2);
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_ERR_UNSUPPORTED_OP;
    }

    /* NOP */
    if (opcode == 0x90) {
        out->op = OP_NOP;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* XCHG rax, r64 / eax, r32 (0x91..0x97) */
    if (opcode >= 0x91 && opcode <= 0x97) {
        out->op = OP_XCHG;
        out->operand_size = op_size;
        out->dst.type = OPND_REG;
        out->dst.reg = REG_RAX;
        out->dst.size_bits = op_size;
        out->src.type = OPND_REG;
        out->src.reg = (X64Reg)((opcode - 0x90) | (rex_b ? 8u : 0u));
        out->src.size_bits = op_size;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* XCHG r/m, r (0x87) */
    if (opcode == 0x87) {
        if (pos >= avail) return MYBOX64_ERR_DECODE;
        uint8_t modrm = bytes[pos++];
        uint8_t reg_idx = (uint8_t)(((modrm >> 3) & 7u) | (rex_r ? 8u : 0u));
        DecodedOperand rm_op = {0};
        bool ok = false;
        decode_modrm_rm(bytes, avail, &pos, modrm, rex_b, op_size, has_rex, &rm_op, &ok);
        if (!ok) return MYBOX64_ERR_DECODE;
        out->op = OP_XCHG;
        out->operand_size = op_size;
        out->dst = rm_op;
        out->src.type = OPND_REG;
        out->src.reg = (X64Reg)reg_idx;
        out->src.size_bits = op_size;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* LEA r, [mem] (0x8D) */
    if (opcode == 0x8D) {
        if (pos >= avail) return MYBOX64_ERR_DECODE;
        uint8_t modrm = bytes[pos++];
        uint8_t reg_idx = (uint8_t)(((modrm >> 3) & 7u) | (rex_r ? 8u : 0u));
        DecodedOperand rm_op = {0};
        bool ok = false;
        decode_modrm_rm(bytes, avail, &pos, modrm, rex_b, 64, has_rex, &rm_op, &ok);
        if (!ok || rm_op.type != OPND_MEM_REG) return MYBOX64_ERR_DECODE;
        out->op = OP_LEA;
        out->operand_size = op_size;
        out->dst.type = OPND_REG;
        out->dst.reg = (X64Reg)reg_idx;
        out->dst.size_bits = op_size;
        out->src = rm_op;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* TEST r/m, r (0x84 / 0x85) */
    if (opcode == 0x84 || opcode == 0x85) {
        if (pos >= avail) return MYBOX64_ERR_DECODE;
        uint8_t sz = (opcode == 0x84) ? 8 : op_size;
        uint8_t modrm = bytes[pos++];
        uint8_t reg_idx = (uint8_t)(((modrm >> 3) & 7u) | (rex_r ? 8u : 0u));
        DecodedOperand rm_op = {0};
        bool ok = false;
        decode_modrm_rm(bytes, avail, &pos, modrm, rex_b, sz, has_rex, &rm_op, &ok);
        if (!ok) return MYBOX64_ERR_DECODE;
        out->op = OP_TEST;
        out->operand_size = sz;
        out->dst = rm_op;
        out->src.type = OPND_REG;
        out->src.reg = (X64Reg)reg_idx;
        out->src.size_bits = sz;
        out->src.high_byte_reg = (sz == 8 && !has_rex && reg_idx >= 4 && reg_idx <= 7);
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* TEST AL/AX/EAX/RAX, imm (0xA8 / 0xA9) */
    if (opcode == 0xA8 || opcode == 0xA9) {
        uint8_t sz = (opcode == 0xA8) ? 8 : op_size;
        uint8_t imm_bytes = (sz == 8) ? 1 : (sz == 16 ? 2 : 4);
        if (pos + imm_bytes > avail) return MYBOX64_ERR_DECODE;
        uint64_t imm = read_le(&bytes[pos], imm_bytes);
        if (sz == 64) imm = (uint64_t)sign_extend(imm, 32);
        pos += imm_bytes;
        out->op = OP_TEST;
        out->operand_size = sz;
        out->dst.type = OPND_REG;
        out->dst.reg = REG_RAX;
        out->dst.size_bits = sz;
        out->src.type = OPND_IMM;
        out->src.size_bits = sz;
        out->src.imm = imm;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* Unary Group 3: 0xF7 (TEST /0, NOT /2, NEG /3) */
    if (opcode == 0xF7) {
        if (pos >= avail) return MYBOX64_ERR_DECODE;
        uint8_t modrm = bytes[pos++];
        uint8_t ext = (modrm >> 3) & 7u;
        DecodedOperand rm_op = {0};
        bool ok = false;
        decode_modrm_rm(bytes, avail, &pos, modrm, rex_b, op_size, has_rex, &rm_op, &ok);
        if (!ok) return MYBOX64_ERR_DECODE;
        if (ext == 2) {
            out->op = OP_NOT;
            out->dst = rm_op;
        } else if (ext == 3) {
            out->op = OP_NEG;
            out->dst = rm_op;
        } else if (ext == 0) {
            uint8_t imm_bytes = (op_size == 16) ? 2 : 4;
            if (pos + imm_bytes > avail) return MYBOX64_ERR_DECODE;
            uint64_t imm = read_le(&bytes[pos], imm_bytes);
            if (op_size == 64) imm = (uint64_t)sign_extend(imm, 32);
            pos += imm_bytes;
            out->op = OP_TEST;
            out->dst = rm_op;
            out->src.type = OPND_IMM;
            out->src.size_bits = op_size;
            out->src.imm = imm;
        } else {
            snprintf(out->error_msg, sizeof(out->error_msg), "Unsupported 0xF7 /%u extension", ext);
            return MYBOX64_ERR_UNSUPPORTED_OP;
        }
        out->operand_size = op_size;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* Group 5: 0xFF (INC /0, DEC /1), Group 4: 0xFE (INC /0, DEC /1 byte) */
    if (opcode == 0xFF || opcode == 0xFE) {
        if (pos >= avail) return MYBOX64_ERR_DECODE;
        uint8_t sz = (opcode == 0xFE) ? 8 : op_size;
        uint8_t modrm = bytes[pos++];
        uint8_t ext = (modrm >> 3) & 7u;
        DecodedOperand rm_op = {0};
        bool ok = false;
        decode_modrm_rm(bytes, avail, &pos, modrm, rex_b, sz, has_rex, &rm_op, &ok);
        if (!ok) return MYBOX64_ERR_DECODE;
        if (ext == 0) out->op = OP_INC;
        else if (ext == 1) out->op = OP_DEC;
        else if (opcode == 0xFF && ext == 2) {
            out->op = OP_CALL;
            out->operand_size = 64;
            rm_op.size_bits = 64;
            out->dst = rm_op;
            out->length = (uint8_t)pos;
            memcpy(out->raw, bytes, out->length);
            return MYBOX64_OK;
        } else {
            snprintf(out->error_msg, sizeof(out->error_msg), "Unsupported 0x%02X /%u extension", opcode, ext);
            return MYBOX64_ERR_UNSUPPORTED_OP;
        }
        out->operand_size = sz;
        out->dst = rm_op;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* Shift Group 2: 0xC1 (r/m, imm8), 0xD1 (r/m, 1) */
    if (opcode == 0xC1 || opcode == 0xD1) {
        if (pos >= avail) return MYBOX64_ERR_DECODE;
        uint8_t modrm = bytes[pos++];
        uint8_t ext = (modrm >> 3) & 7u;
        DecodedOperand rm_op = {0};
        bool ok = false;
        decode_modrm_rm(bytes, avail, &pos, modrm, rex_b, op_size, has_rex, &rm_op, &ok);
        if (!ok) return MYBOX64_ERR_DECODE;
        if (ext == 4) out->op = OP_SHL;
        else if (ext == 5) out->op = OP_SHR;
        else if (ext == 7) out->op = OP_SAR;
        else {
            snprintf(out->error_msg, sizeof(out->error_msg), "Unsupported shift 0x%02X /%u", opcode, ext);
            return MYBOX64_ERR_UNSUPPORTED_OP;
        }
        uint64_t count = 1;
        if (opcode == 0xC1) {
            if (pos + 1 > avail) return MYBOX64_ERR_DECODE;
            count = bytes[pos++];
        }
        out->operand_size = op_size;
        out->dst = rm_op;
        out->src.type = OPND_IMM;
        out->src.size_bits = 8;
        out->src.imm = count;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* HLT */
    if (opcode == 0xF4) {
        out->op = OP_HLT;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* INT3 */
    if (opcode == 0xCC) {
        out->op = OP_INT3;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* RET */
    if (opcode == 0xC3) {
        out->op = OP_RET;
        out->operand_size = 64;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* PUSH r64 (0x50..0x57) */
    if (opcode >= 0x50 && opcode <= 0x57) {
        out->op = OP_PUSH;
        out->operand_size = 64;
        out->src.type = OPND_REG;
        out->src.reg = (X64Reg)((opcode - 0x50) | (rex_b ? 8u : 0u));
        out->src.size_bits = 64;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* POP r64 (0x58..0x5F) */
    if (opcode >= 0x58 && opcode <= 0x5F) {
        out->op = OP_POP;
        out->operand_size = 64;
        out->dst.type = OPND_REG;
        out->dst.reg = (X64Reg)((opcode - 0x58) | (rex_b ? 8u : 0u));
        out->dst.size_bits = 64;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* MOV r8, imm8 (0xB0..0xB7) */
    if (opcode >= 0xB0 && opcode <= 0xB7) {
        if (pos + 1 > avail) return MYBOX64_ERR_DECODE;
        uint8_t r = (uint8_t)((opcode - 0xB0) | (rex_b ? 8u : 0u));
        out->op = OP_MOV;
        out->operand_size = 8;
        out->dst.type = OPND_REG;
        out->dst.reg = (X64Reg)r;
        out->dst.size_bits = 8;
        out->dst.high_byte_reg = (!has_rex && r >= 4 && r <= 7);
        out->src.type = OPND_IMM;
        out->src.size_bits = 8;
        out->src.imm = bytes[pos++];
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* MOV r16/32/64, imm16/32/64 (0xB8..0xBF) */
    if (opcode >= 0xB8 && opcode <= 0xBF) {
        uint8_t imm_bytes = op_size / 8;
        if (pos + imm_bytes > avail) return MYBOX64_ERR_DECODE;
        out->op = OP_MOV;
        out->dst.type = OPND_REG;
        out->dst.reg = (X64Reg)((opcode - 0xB8) | (rex_b ? 8u : 0u));
        out->dst.size_bits = op_size;
        out->src.type = OPND_IMM;
        out->src.size_bits = op_size;
        out->src.imm = read_le(&bytes[pos], imm_bytes);
        pos += imm_bytes;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* MOV r/m, r (0x88, 0x89) and MOV r, r/m (0x8A, 0x8B) */
    if (opcode == 0x88 || opcode == 0x89 || opcode == 0x8A || opcode == 0x8B) {
        if (pos >= avail) return MYBOX64_ERR_DECODE;
        uint8_t sz = (opcode == 0x88 || opcode == 0x8A) ? 8 : op_size;
        uint8_t modrm = bytes[pos++];
        uint8_t reg_idx = (uint8_t)(((modrm >> 3) & 7u) | (rex_r ? 8u : 0u));
        DecodedOperand rm_op = {0};
        bool ok = false;
        decode_modrm_rm(bytes, avail, &pos, modrm, rex_b, sz, has_rex, &rm_op, &ok);
        if (!ok) return MYBOX64_ERR_DECODE;

        DecodedOperand reg_op = {0};
        reg_op.type = OPND_REG;
        reg_op.reg = (X64Reg)reg_idx;
        reg_op.size_bits = sz;
        reg_op.high_byte_reg = (sz == 8 && !has_rex && reg_idx >= 4 && reg_idx <= 7);

        out->op = OP_MOV;
        out->operand_size = sz;
        if (opcode == 0x88 || opcode == 0x89) {
            out->dst = rm_op;
            out->src = reg_op;
        } else {
            out->dst = reg_op;
            out->src = rm_op;
        }
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* MOV r/m, imm32 (0xC7 /0) */
    if (opcode == 0xC7) {
        if (pos >= avail) return MYBOX64_ERR_DECODE;
        uint8_t modrm = bytes[pos++];
        if (((modrm >> 3) & 7u) != 0) {
            snprintf(out->error_msg, sizeof(out->error_msg), "Unsupported 0xC7 /%u extension", (modrm >> 3) & 7u);
            return MYBOX64_ERR_UNSUPPORTED_OP;
        }
        DecodedOperand rm_op = {0};
        bool ok = false;
        decode_modrm_rm(bytes, avail, &pos, modrm, rex_b, op_size, has_rex, &rm_op, &ok);
        if (!ok) return MYBOX64_ERR_DECODE;
        uint8_t imm_bytes = (op_size == 16) ? 2 : 4;
        if (pos + imm_bytes > avail) return MYBOX64_ERR_DECODE;
        uint64_t imm = read_le(&bytes[pos], imm_bytes);
        if (op_size == 64) imm = (uint64_t)sign_extend(imm, 32);
        pos += imm_bytes;

        out->op = OP_MOV;
        out->dst = rm_op;
        out->src.type = OPND_IMM;
        out->src.size_bits = op_size;
        out->src.imm = imm;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* Standard ALU r/m, r and r, r/m forms: ADD/OR/AND/SUB/XOR/CMP */
    if (opcode <= 0x3D && (opcode & 7u) <= 5u) {
        uint8_t group = (opcode >> 3) & 7u;
        MyBox64Op alu = alu_op_from_ext(group);
        if (alu != OP_INVALID) {
            uint8_t sub = opcode & 7u;
            if (sub == 4 || sub == 5) {
                uint8_t sz = (sub == 4) ? 8 : op_size;
                uint8_t imm_bytes = (sz == 8) ? 1 : (sz == 16 ? 2 : 4);
                if (pos + imm_bytes > avail) return MYBOX64_ERR_DECODE;
                uint64_t imm = read_le(&bytes[pos], imm_bytes);
                if (sz == 64) imm = (uint64_t)sign_extend(imm, 32);
                pos += imm_bytes;
                out->op = alu;
                out->operand_size = sz;
                out->dst.type = OPND_REG;
                out->dst.reg = REG_RAX;
                out->dst.size_bits = sz;
                out->src.type = OPND_IMM;
                out->src.size_bits = sz;
                out->src.imm = imm;
                out->length = (uint8_t)pos;
                memcpy(out->raw, bytes, out->length);
                return MYBOX64_OK;
            }
            if (pos >= avail) return MYBOX64_ERR_DECODE;
            uint8_t sz = (sub == 0 || sub == 2) ? 8 : op_size;
            uint8_t modrm = bytes[pos++];
            uint8_t reg_idx = (uint8_t)(((modrm >> 3) & 7u) | (rex_r ? 8u : 0u));
            DecodedOperand rm_op = {0};
            bool ok = false;
            decode_modrm_rm(bytes, avail, &pos, modrm, rex_b, sz, has_rex, &rm_op, &ok);
            if (!ok) return MYBOX64_ERR_DECODE;

            DecodedOperand reg_op = {0};
            reg_op.type = OPND_REG;
            reg_op.reg = (X64Reg)reg_idx;
            reg_op.size_bits = sz;
            reg_op.high_byte_reg = (sz == 8 && !has_rex && reg_idx >= 4 && reg_idx <= 7);

            out->op = alu;
            out->operand_size = sz;
            if (sub == 0 || sub == 1) {
                out->dst = rm_op;
                out->src = reg_op;
            } else {
                out->dst = reg_op;
                out->src = rm_op;
            }
            out->length = (uint8_t)pos;
            memcpy(out->raw, bytes, out->length);
            return MYBOX64_OK;
        }
    }

    /* ALU Group 1: 0x80, 0x81, 0x83 */
    if (opcode == 0x80 || opcode == 0x81 || opcode == 0x83) {
        if (pos >= avail) return MYBOX64_ERR_DECODE;
        uint8_t modrm = bytes[pos++];
        MyBox64Op alu = alu_op_from_ext((modrm >> 3) & 7u);
        if (alu == OP_INVALID) {
            snprintf(out->error_msg, sizeof(out->error_msg), "Unsupported ALU 0x%02X /%u", opcode, (modrm >> 3) & 7u);
            return MYBOX64_ERR_UNSUPPORTED_OP;
        }
        uint8_t sz = (opcode == 0x80) ? 8 : op_size;
        DecodedOperand rm_op = {0};
        bool ok = false;
        decode_modrm_rm(bytes, avail, &pos, modrm, rex_b, sz, has_rex, &rm_op, &ok);
        if (!ok) return MYBOX64_ERR_DECODE;

        uint8_t imm_bytes = (opcode == 0x80 || opcode == 0x83) ? 1 : (sz == 16 ? 2 : 4);
        if (pos + imm_bytes > avail) return MYBOX64_ERR_DECODE;
        uint64_t imm = read_le(&bytes[pos], imm_bytes);
        if (opcode == 0x83) imm = (uint64_t)sign_extend(imm, 8);
        else if (opcode == 0x81 && sz == 64) imm = (uint64_t)sign_extend(imm, 32);
        pos += imm_bytes;

        out->op = alu;
        out->operand_size = sz;
        out->dst = rm_op;
        out->src.type = OPND_IMM;
        out->src.size_bits = sz;
        out->src.imm = imm;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* Short relative JMP (0xEB) and Jcc (0x72..0x7F) */
    if (opcode == 0xEB || jcc_op_from_byte(opcode) != OP_INVALID) {
        if (pos + 1 > avail) return MYBOX64_ERR_DECODE;
        out->op = (opcode == 0xEB) ? OP_JMP : jcc_op_from_byte(opcode);
        out->dst.type = OPND_REL;
        out->dst.rel = sign_extend(read_le(&bytes[pos], 1), 8);
        pos += 1;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    /* Near relative JMP (0xE9) / CALL (0xE8) */
    if (opcode == 0xE9 || opcode == 0xE8) {
        if (pos + 4 > avail) return MYBOX64_ERR_DECODE;
        out->op = (opcode == 0xE9) ? OP_JMP : OP_CALL;
        out->dst.type = OPND_REL;
        out->dst.rel = sign_extend(read_le(&bytes[pos], 4), 32);
        pos += 4;
        out->length = (uint8_t)pos;
        memcpy(out->raw, bytes, out->length);
        return MYBOX64_OK;
    }

    snprintf(out->error_msg, sizeof(out->error_msg), "Unsupported x86_64 opcode: 0x%02X", opcode);
    out->length = (uint8_t)pos;
    memcpy(out->raw, bytes, out->length);
    return MYBOX64_ERR_UNSUPPORTED_OP;
}

const char *mybox64_op_name(MyBox64Op op) {
    switch (op) {
        case OP_NOP:     return "nop";
        case OP_MOV:     return "mov";
        case OP_MOVZX:   return "movzx";
        case OP_MOVSX:   return "movsx";
        case OP_LEA:     return "lea";
        case OP_XCHG:    return "xchg";
        case OP_ADD:     return "add";
        case OP_SUB:     return "sub";
        case OP_XOR:     return "xor";
        case OP_AND:     return "and";
        case OP_OR:      return "or";
        case OP_CMP:     return "cmp";
        case OP_TEST:    return "test";
        case OP_INC:     return "inc";
        case OP_DEC:     return "dec";
        case OP_NEG:     return "neg";
        case OP_NOT:     return "not";
        case OP_SHL:     return "shl";
        case OP_SHR:     return "shr";
        case OP_SAR:     return "sar";
        case OP_IMUL:    return "imul";
        case OP_PUSH:    return "push";
        case OP_POP:     return "pop";
        case OP_JMP:     return "jmp";
        case OP_JE:      return "je";
        case OP_JNE:     return "jne";
        case OP_JB:      return "jb";
        case OP_JAE:     return "jae";
        case OP_JBE:     return "jbe";
        case OP_JA:      return "ja";
        case OP_JL:      return "jl";
        case OP_JGE:     return "jge";
        case OP_JLE:     return "jle";
        case OP_JG:      return "jg";
        case OP_CALL:    return "call";
        case OP_RET:     return "ret";
        case OP_SYSCALL: return "syscall";
        case OP_HLT:     return "hlt";
        case OP_INT3:    return "int3";
        default:         return "invalid";
    }
}

static void fmt_opnd(const DecodedOperand *o, char *buf, size_t n) {
    switch (o->type) {
        case OPND_REG:
            snprintf(buf, n, "%s", mybox64_reg_name(o->reg, o->size_bits, o->high_byte_reg));
            break;
        case OPND_MEM_REG:
            if (o->disp == 0)
                snprintf(buf, n, "[%s]", mybox64_reg_name(o->reg, 64, false));
            else if (o->disp > 0)
                snprintf(buf, n, "[%s+0x%llx]", mybox64_reg_name(o->reg, 64, false), (unsigned long long)o->disp);
            else
                snprintf(buf, n, "[%s-0x%llx]", mybox64_reg_name(o->reg, 64, false), (unsigned long long)(-o->disp));
            break;
        case OPND_IMM:
            snprintf(buf, n, "0x%llx", (unsigned long long)o->imm);
            break;
        case OPND_REL:
            snprintf(buf, n, "%+lld", (long long)o->rel);
            break;
        default:
            buf[0] = '\0';
            break;
    }
}

void mybox64_format_instr(const DecodedInstr *instr, char *buf, size_t buf_size) {
    if (!instr || !buf || buf_size == 0) return;
    char d[48] = {0}, s[48] = {0};
    fmt_opnd(&instr->dst, d, sizeof(d));
    fmt_opnd(&instr->src, s, sizeof(s));
    if (instr->dst.type != OPND_NONE && instr->src.type != OPND_NONE) {
        snprintf(buf, buf_size, "%s %s, %s", mybox64_op_name(instr->op), d, s);
    } else if (instr->dst.type != OPND_NONE) {
        snprintf(buf, buf_size, "%s %s", mybox64_op_name(instr->op), d);
    } else if (instr->src.type != OPND_NONE) {
        snprintf(buf, buf_size, "%s %s", mybox64_op_name(instr->op), s);
    } else {
        snprintf(buf, buf_size, "%s", mybox64_op_name(instr->op));
    }
}
