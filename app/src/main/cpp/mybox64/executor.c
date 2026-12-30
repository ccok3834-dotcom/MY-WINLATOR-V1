#include "mybox64.h"
#include <stdio.h>
#include <string.h>

static uint64_t mask_size(uint64_t val, uint8_t bits) {
    switch (bits) {
        case 8:  return val & 0xFFULL;
        case 16: return val & 0xFFFFULL;
        case 32: return val & 0xFFFFFFFFULL;
        default: return val;
    }
}

static int64_t sign_ext(uint64_t val, uint8_t bits) {
    uint64_t shift = 64u - bits;
    return (int64_t)(val << shift) >> shift;
}

static MyBox64Status read_operand(MyBox64Cpu *cpu, const DecodedOperand *opnd, uint64_t *out) {
    switch (opnd->type) {
        case OPND_IMM:
            *out = mask_size(opnd->imm, opnd->size_bits);
            return MYBOX64_OK;
        case OPND_REG:
            *out = mybox64_reg_read(&cpu->regs, opnd->reg, opnd->size_bits, opnd->high_byte_reg);
            return MYBOX64_OK;
        case OPND_MEM_REG: {
            uint64_t base = mybox64_reg_read(&cpu->regs, opnd->reg, 64, false);
            uint64_t addr = (uint64_t)((int64_t)base + opnd->disp);
            uint64_t val = 0;
            size_t n = opnd->size_bits / 8;
            MyBox64Status st = mybox64_mem_read(&cpu->mem, addr, &val, n);
            if (st != MYBOX64_OK) return st;
            *out = mask_size(val, opnd->size_bits);
            return MYBOX64_OK;
        }
        default:
            return MYBOX64_ERR_INVALID_ARG;
    }
}

static MyBox64Status write_operand(MyBox64Cpu *cpu, const DecodedOperand *opnd, uint64_t val) {
    switch (opnd->type) {
        case OPND_REG:
            mybox64_reg_write(&cpu->regs, opnd->reg, val, opnd->size_bits, opnd->high_byte_reg);
            return MYBOX64_OK;
        case OPND_MEM_REG: {
            uint64_t base = mybox64_reg_read(&cpu->regs, opnd->reg, 64, false);
            uint64_t addr = (uint64_t)((int64_t)base + opnd->disp);
            uint64_t masked = mask_size(val, opnd->size_bits);
            size_t n = opnd->size_bits / 8;
            return mybox64_mem_write(&cpu->mem, addr, &masked, n);
        }
        default:
            return MYBOX64_ERR_INVALID_ARG;
    }
}

static MyBox64Status stack_push64(MyBox64Cpu *cpu, uint64_t value) {
    uint64_t new_rsp = cpu->regs.gpr[REG_RSP] - 8;
    if (new_rsp < cpu->stack_base) {
        snprintf(cpu->last_error, sizeof(cpu->last_error), "Stack overflow at RSP=0x%llx", (unsigned long long)new_rsp);
        return MYBOX64_ERR_STACK_OVERFLOW;
    }
    MyBox64Status st = mybox64_mem_write(&cpu->mem, new_rsp, &value, 8);
    if (st != MYBOX64_OK) return st;
    cpu->regs.gpr[REG_RSP] = new_rsp;
    return MYBOX64_OK;
}

static MyBox64Status stack_pop64(MyBox64Cpu *cpu, uint64_t *out) {
    uint64_t rsp = cpu->regs.gpr[REG_RSP];
    if (rsp + 8 > cpu->stack_base + cpu->stack_size) {
        snprintf(cpu->last_error, sizeof(cpu->last_error), "Stack underflow at RSP=0x%llx", (unsigned long long)rsp);
        return MYBOX64_ERR_STACK_UNDERFLOW;
    }
    MyBox64Status st = mybox64_mem_read(&cpu->mem, rsp, out, 8);
    if (st != MYBOX64_OK) return st;
    cpu->regs.gpr[REG_RSP] = rsp + 8;
    return MYBOX64_OK;
}

static bool eval_jcc(MyBox64Op op, uint64_t f) {
    bool cf = (f & RFLAG_CF) != 0;
    bool zf = (f & RFLAG_ZF) != 0;
    bool sf = (f & RFLAG_SF) != 0;
    bool of = (f & RFLAG_OF) != 0;
    switch (op) {
        case OP_JE:  return zf;
        case OP_JNE: return !zf;
        case OP_JB:  return cf;
        case OP_JAE: return !cf;
        case OP_JBE: return cf || zf;
        case OP_JA:  return !cf && !zf;
        case OP_JL:  return sf != of;
        case OP_JGE: return sf == of;
        case OP_JLE: return zf || (sf != of);
        case OP_JG:  return !zf && (sf == of);
        default:     return false;
    }
}

MyBox64Status mybox64_exec_instr(MyBox64Cpu *cpu, const DecodedInstr *instr) {
    if (!cpu || !instr) return MYBOX64_ERR_INVALID_ARG;

    uint64_t next_rip = cpu->regs.rip + instr->length;
    MyBox64Status st = MYBOX64_OK;
    uint64_t a = 0, b = 0, r = 0;

    switch (instr->op) {
        case OP_NOP:
            cpu->regs.rip = next_rip;
            break;

        case OP_HLT:
            cpu->halted = true;
            cpu->regs.rip = next_rip;
            return MYBOX64_ERR_HALTED;

        case OP_INT3:
            cpu->regs.rip = next_rip;
            return MYBOX64_ERR_BREAKPOINT;

        case OP_SYSCALL:
            cpu->syscalls_trapped++;
            cpu->regs.rip = next_rip;
            return MYBOX64_ERR_SYSCALL;

        case OP_MOV:
            st = read_operand(cpu, &instr->src, &b);
            if (st != MYBOX64_OK) return st;
            st = write_operand(cpu, &instr->dst, b);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;

        case OP_MOVZX:
            st = read_operand(cpu, &instr->src, &b);
            if (st != MYBOX64_OK) return st;
            st = write_operand(cpu, &instr->dst, mask_size(b, instr->src.size_bits));
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;

        case OP_MOVSX:
            st = read_operand(cpu, &instr->src, &b);
            if (st != MYBOX64_OK) return st;
            st = write_operand(cpu, &instr->dst, (uint64_t)sign_ext(b, instr->src.size_bits));
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;

        case OP_LEA: {
            uint64_t base = mybox64_reg_read(&cpu->regs, instr->src.reg, 64, false);
            uint64_t addr = (uint64_t)((int64_t)base + instr->src.disp);
            st = write_operand(cpu, &instr->dst, addr);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;
        }

        case OP_XCHG:
            st = read_operand(cpu, &instr->dst, &a);
            if (st != MYBOX64_OK) return st;
            st = read_operand(cpu, &instr->src, &b);
            if (st != MYBOX64_OK) return st;
            st = write_operand(cpu, &instr->dst, b);
            if (st != MYBOX64_OK) return st;
            st = write_operand(cpu, &instr->src, a);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;

        case OP_ADD:
            st = read_operand(cpu, &instr->dst, &a);
            if (st != MYBOX64_OK) return st;
            st = read_operand(cpu, &instr->src, &b);
            if (st != MYBOX64_OK) return st;
            r = a + b;
            mybox64_update_flags_add(&cpu->regs, a, b, r, instr->operand_size);
            st = write_operand(cpu, &instr->dst, r);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;

        case OP_INC: {
            uint64_t saved_cf = cpu->regs.rflags & RFLAG_CF;
            st = read_operand(cpu, &instr->dst, &a);
            if (st != MYBOX64_OK) return st;
            r = a + 1;
            mybox64_update_flags_add(&cpu->regs, a, 1, r, instr->operand_size);
            cpu->regs.rflags = (cpu->regs.rflags & ~RFLAG_CF) | saved_cf; /* INC preserves CF */
            st = write_operand(cpu, &instr->dst, r);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;
        }

        case OP_SUB:
            st = read_operand(cpu, &instr->dst, &a);
            if (st != MYBOX64_OK) return st;
            st = read_operand(cpu, &instr->src, &b);
            if (st != MYBOX64_OK) return st;
            r = a - b;
            mybox64_update_flags_sub(&cpu->regs, a, b, r, instr->operand_size);
            st = write_operand(cpu, &instr->dst, r);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;

        case OP_DEC: {
            uint64_t saved_cf = cpu->regs.rflags & RFLAG_CF;
            st = read_operand(cpu, &instr->dst, &a);
            if (st != MYBOX64_OK) return st;
            r = a - 1;
            mybox64_update_flags_sub(&cpu->regs, a, 1, r, instr->operand_size);
            cpu->regs.rflags = (cpu->regs.rflags & ~RFLAG_CF) | saved_cf; /* DEC preserves CF */
            st = write_operand(cpu, &instr->dst, r);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;
        }

        case OP_NEG:
            st = read_operand(cpu, &instr->dst, &a);
            if (st != MYBOX64_OK) return st;
            r = 0 - a;
            mybox64_update_flags_sub(&cpu->regs, 0, a, r, instr->operand_size);
            if (mask_size(a, instr->operand_size) == 0) cpu->regs.rflags &= ~RFLAG_CF;
            else cpu->regs.rflags |= RFLAG_CF;
            st = write_operand(cpu, &instr->dst, r);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;

        case OP_NOT:
            st = read_operand(cpu, &instr->dst, &a);
            if (st != MYBOX64_OK) return st;
            r = ~a;
            st = write_operand(cpu, &instr->dst, r);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;

        case OP_CMP:
            st = read_operand(cpu, &instr->dst, &a);
            if (st != MYBOX64_OK) return st;
            st = read_operand(cpu, &instr->src, &b);
            if (st != MYBOX64_OK) return st;
            r = a - b;
            mybox64_update_flags_sub(&cpu->regs, a, b, r, instr->operand_size);
            cpu->regs.rip = next_rip;
            break;

        case OP_TEST:
            st = read_operand(cpu, &instr->dst, &a);
            if (st != MYBOX64_OK) return st;
            st = read_operand(cpu, &instr->src, &b);
            if (st != MYBOX64_OK) return st;
            r = a & b;
            mybox64_update_flags_logic(&cpu->regs, r, instr->operand_size);
            cpu->regs.rip = next_rip;
            break;

        case OP_XOR:
            st = read_operand(cpu, &instr->dst, &a);
            if (st != MYBOX64_OK) return st;
            st = read_operand(cpu, &instr->src, &b);
            if (st != MYBOX64_OK) return st;
            r = a ^ b;
            mybox64_update_flags_logic(&cpu->regs, r, instr->operand_size);
            st = write_operand(cpu, &instr->dst, r);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;

        case OP_AND:
            st = read_operand(cpu, &instr->dst, &a);
            if (st != MYBOX64_OK) return st;
            st = read_operand(cpu, &instr->src, &b);
            if (st != MYBOX64_OK) return st;
            r = a & b;
            mybox64_update_flags_logic(&cpu->regs, r, instr->operand_size);
            st = write_operand(cpu, &instr->dst, r);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;

        case OP_OR:
            st = read_operand(cpu, &instr->dst, &a);
            if (st != MYBOX64_OK) return st;
            st = read_operand(cpu, &instr->src, &b);
            if (st != MYBOX64_OK) return st;
            r = a | b;
            mybox64_update_flags_logic(&cpu->regs, r, instr->operand_size);
            st = write_operand(cpu, &instr->dst, r);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;

        case OP_SHL:
        case OP_SHR:
        case OP_SAR: {
            uint8_t mask = (instr->operand_size == 64) ? 63u : 31u;
            st = read_operand(cpu, &instr->dst, &a);
            if (st != MYBOX64_OK) return st;
            st = read_operand(cpu, &instr->src, &b);
            if (st != MYBOX64_OK) return st;
            uint8_t sh = (uint8_t)(b & mask);
            uint64_t ma = mask_size(a, instr->operand_size);
            if (instr->op == OP_SHL) r = mask_size(ma << sh, instr->operand_size);
            else if (instr->op == OP_SHR) r = ma >> sh;
            else r = mask_size((uint64_t)(sign_ext(ma, instr->operand_size) >> sh), instr->operand_size);
            if (sh != 0) mybox64_update_flags_logic(&cpu->regs, r, instr->operand_size);
            st = write_operand(cpu, &instr->dst, r);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;
        }

        case OP_IMUL: {
            st = read_operand(cpu, &instr->dst, &a);
            if (st != MYBOX64_OK) return st;
            st = read_operand(cpu, &instr->src, &b);
            if (st != MYBOX64_OK) return st;
            int64_t sa = sign_ext(a, instr->operand_size);
            int64_t sb = sign_ext(b, instr->operand_size);
            r = (uint64_t)(sa * sb);
            st = write_operand(cpu, &instr->dst, r);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;
        }

        case OP_PUSH:
            st = read_operand(cpu, &instr->src, &a);
            if (st != MYBOX64_OK) return st;
            st = stack_push64(cpu, a);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;

        case OP_POP:
            st = stack_pop64(cpu, &a);
            if (st != MYBOX64_OK) return st;
            st = write_operand(cpu, &instr->dst, a);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = next_rip;
            break;

        case OP_JMP:
            cpu->regs.rip = (uint64_t)((int64_t)next_rip + instr->dst.rel);
            break;

        case OP_JE:
        case OP_JNE:
        case OP_JB:
        case OP_JAE:
        case OP_JBE:
        case OP_JA:
        case OP_JL:
        case OP_JGE:
        case OP_JLE:
        case OP_JG:
            if (eval_jcc(instr->op, cpu->regs.rflags)) {
                cpu->regs.rip = (uint64_t)((int64_t)next_rip + instr->dst.rel);
            } else {
                cpu->regs.rip = next_rip;
            }
            break;

        case OP_CALL:
            st = stack_push64(cpu, next_rip);
            if (st != MYBOX64_OK) return st;
            if (instr->dst.type == OPND_REL) {
                cpu->regs.rip = (uint64_t)((int64_t)next_rip + instr->dst.rel);
            } else {
                st = read_operand(cpu, &instr->dst, &a);
                if (st != MYBOX64_OK) return st;
                cpu->regs.rip = a;
            }
            break;

        case OP_RET:
            st = stack_pop64(cpu, &a);
            if (st != MYBOX64_OK) return st;
            cpu->regs.rip = a;
            break;

        default:
            snprintf(cpu->last_error, sizeof(cpu->last_error), "Unsupported op: %s", mybox64_op_name(instr->op));
            return MYBOX64_ERR_UNSUPPORTED_OP;
    }

    cpu->instructions_executed++;
    return MYBOX64_OK;
}
