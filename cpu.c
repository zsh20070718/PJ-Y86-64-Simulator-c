#include "cpu_common.h"

void fetch(CPU *cpu)
{
    uint64_t opcode = read_mem(cpu, cpu->pc, 1);
    if (cpu->stat != AOK) return;
    cpu->icode = (int)(opcode >> 4);
    cpu->ifun = (int)(opcode & 0xf);

    int has_reg = 0;
    int has_constant = 0;
    int max_ifun = 0;
    switch (cpu->icode) {
    case I_HALT:
    case I_NOP:
    case I_RET:
        break;
    case I_RRMOVQ:
        has_reg = 1;
        max_ifun = 6;
        break;
    case I_IRMOVQ:
    case I_RMMOVQ:
    case I_MRMOVQ:
        has_reg = 1;
        has_constant = 1;
        break;
    case I_ALU:
        has_reg = 1;
        max_ifun = 3;
        break;
    case I_JMP:
        has_constant = 1;
        max_ifun = 6;
        break;
    case I_CALL:
        has_constant = 1;
        break;
    case I_PUSHQ:
    case I_POPQ:
        has_reg = 1;
        break;
    default:
        cpu->stat = INS;
        return;
    }
    if (cpu->ifun > max_ifun) {
        cpu->stat = INS;
        return;
    }
    if (cpu->icode == I_HALT) {
        cpu->stat = HLT;
        return;
    }

    uint64_t next = cpu->pc + 1;
    cpu->rA = cpu->rB = RNONE;
    cpu->valC = 0;
    if (has_reg) {
        uint64_t regs = read_mem(cpu, next, 1);
        if (cpu->stat != AOK) return;
        next++;
        cpu->rA = (int)(regs >> 4);
        cpu->rB = (int)(regs & 0xf);

        int no_rA = cpu->icode == I_IRMOVQ;
        int no_rB = cpu->icode == I_PUSHQ || cpu->icode == I_POPQ;
        if ((cpu->rA == RNONE) != no_rA || (cpu->rB == RNONE) != no_rB) {
            cpu->stat = INS;
            return;
        }
    }
    if (has_constant) {
        cpu->valC = read_mem(cpu, next, 8);
        if (cpu->stat != AOK) return;
        next += 8;
    }
    cpu->valP = next;
}

void decode(CPU *cpu)
{
    int srcA = RNONE;
    int srcB = RNONE;
    switch (cpu->icode) {
    case I_RRMOVQ:
        srcA = cpu->rA;
        break;
    case I_RMMOVQ:
    case I_ALU:
        srcA = cpu->rA;
        srcB = cpu->rB;
        break;
    case I_MRMOVQ:
        srcB = cpu->rB;
        break;
    case I_PUSHQ:
        srcA = cpu->rA;
        srcB = RSP;
        break;
    case I_CALL:
        srcB = RSP;
        break;
    case I_POPQ:
    case I_RET:
        srcA = srcB = RSP;
        break;
    }
    cpu->valA = srcA == RNONE ? 0 : cpu->reg[srcA];
    cpu->valB = srcB == RNONE ? 0 : cpu->reg[srcB];
}

void execute(CPU *cpu)
{
    cpu->valE = 0;
    cpu->cnd = 0;
    switch (cpu->icode) {
    case I_RRMOVQ:
        cpu->valE = cpu->valA;
        cpu->cnd = check_cond(cpu, cpu->ifun);
        break;
    case I_IRMOVQ:
        cpu->valE = cpu->valC;
        break;
    case I_RMMOVQ:
    case I_MRMOVQ:
        cpu->valE = cpu->valB + cpu->valC;
        break;
    case I_CALL:
    case I_PUSHQ:
        cpu->valE = cpu->valB - 8;
        break;
    case I_RET:
    case I_POPQ:
        cpu->valE = cpu->valB + 8;
        break;
    case I_ALU: {
        uint64_t a = cpu->valA;
        uint64_t b = cpu->valB;
        uint64_t result;
        uint64_t overflow = 0;
        switch (cpu->ifun) {
        case 0:
            result = b + a;
            overflow = (b ^ result) & (a ^ result);
            break;
        case 1:
            result = b - a;
            overflow = (b ^ a) & (b ^ result);
            break;
        case 2:
            result = b & a;
            break;
        case 3:
            result = b ^ a;
            break;
        default:
            return;
        }
        cpu->valE = result;
        cpu->zf = result == 0;
        cpu->sf = (int)(result >> 63);
        cpu->of = (int)(overflow >> 63);
        break;
    }
    case I_JMP:
        cpu->cnd = check_cond(cpu, cpu->ifun);
        break;
    }
}

void memory_stage(CPU *cpu)
{
    cpu->valM = 0;
    switch (cpu->icode) {
    case I_RMMOVQ:
    case I_PUSHQ:
        write_mem(cpu, cpu->valE, 8, cpu->valA);
        break;
    case I_CALL:
        write_mem(cpu, cpu->valE, 8, cpu->valP);
        break;
    case I_MRMOVQ:
        cpu->valM = read_mem(cpu, cpu->valE, 8);
        break;
    case I_POPQ:
    case I_RET:
        cpu->valM = read_mem(cpu, cpu->valA, 8);
        break;
    }
}

void write_back(CPU *cpu)
{
    switch (cpu->icode) {
    case I_RRMOVQ:
        if (cpu->cnd) cpu->reg[cpu->rB] = cpu->valE;
        break;
    case I_IRMOVQ:
    case I_ALU:
        cpu->reg[cpu->rB] = cpu->valE;
        break;
    case I_MRMOVQ:
        cpu->reg[cpu->rA] = cpu->valM;
        break;
    case I_CALL:
    case I_PUSHQ:
    case I_RET:
        cpu->reg[RSP] = cpu->valE;
        break;
    case I_POPQ:
        cpu->reg[RSP] = cpu->valE;
        cpu->reg[cpu->rA] = cpu->valM;
        break;
    }
}

void update_pc(CPU *cpu)
{
    switch (cpu->icode) {
    case I_CALL:
        cpu->pc = cpu->valC;
        break;
    case I_JMP:
        cpu->pc = cpu->cnd ? cpu->valC : cpu->valP;
        break;
    case I_RET:
        cpu->pc = cpu->valM;
        break;
    default:
        cpu->pc = cpu->valP;
        break;
    }
}
