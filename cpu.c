#include "cpu_common.h"

/* 每个阶段通过 CPU 结构体中的暂存值传递数据。请补全以下六个阶段。 */
void fetch(CPU *cpu)
{
    uint64_t byte0 = read_mem(cpu, cpu->pc, 1);
    if (cpu->stat != AOK) return;
    cpu->icode = (int)(byte0 >> 4);
    cpu->ifun = (int)(byte0 & 15);

    /* TODO: 校验指令和寄存器编码，处理 halt，读取寄存器字节和立即数，计算 valP。
       完成实现后删除下面的占位状态。 */
    /* 合法 icode 只有 0~11（halt~popq），其余一律非法指令 */
    if (cpu->icode > I_POPQ) {
        cpu->stat = INS;
        return;
    }

    /* 没有寄存器字段的指令，rA/rB 先统一置为 RNONE */
    cpu->rA = cpu->rB = RNONE;

    /* halt：停机，PC 停在当前指令，不再计算 valP */
    if (cpu->icode == I_HALT) {
        cpu->stat = HLT;
        return;
    }

    /* 1 字节指令：nop、ret */
    if (cpu->icode == I_NOP || cpu->icode == I_RET) {
        cpu->valP = cpu->pc + 1;
        return;
    }

    /* 9 字节指令：jmp/jXX、call，紧跟 8 字节目标地址，没有寄存器字节 */
    if (cpu->icode == I_JMP || cpu->icode == I_CALL) {
        cpu->valC = read_mem(cpu, cpu->pc + 1, 8);
        if (cpu->stat != AOK) return;
        cpu->valP = cpu->pc + 9;
        return;
    }

    /* 剩余指令都有 rA:rB 字节，先按 2 字节指令处理 */
    uint64_t byte1 = read_mem(cpu, cpu->pc + 1, 1);
    if (cpu->stat != AOK) return;
    cpu->rA = (int)(byte1 >> 4);
    cpu->rB = (int)(byte1 & 15);
    cpu->valP = cpu->pc + 2;

    /* 10 字节指令：irmovq / rmmovq / mrmovq 还要读 8 字节 valC */
    if (cpu->icode == I_IRMOVQ || cpu->icode == I_RMMOVQ || cpu->icode == I_MRMOVQ) {
        cpu->valC = read_mem(cpu, cpu->pc + 2, 8);
        if (cpu->stat != AOK) return;
        cpu->valP = cpu->pc + 10;
    }
}

void decode(CPU *cpu)
{
    /* TODO: 根据指令选择源寄存器，将读取的值写入 valA 和 valB。
       栈操作隐式使用 RSP，RNONE 对应的值为 0。 */
    int srcA = RNONE;
    int srcB = RNONE;

    /* CPU 结构体跨指令复用，先清零，避免残留上一条指令的值 */
    cpu->valA = 0;
    cpu->valB = 0;

    switch (cpu->icode) {
    case I_RRMOVQ:              /* valA = rA，条件传送用 */
        srcA = cpu->rA;
        break;
    case I_ALU:                 /* OPq：两个操作数都来自寄存器 */
        srcA = cpu->rA;
        srcB = cpu->rB;
        break;
    case I_RMMOVQ:              /* 存数：valA 是要写的数据，valB 是基址 */
        srcA = cpu->rA;
        srcB = cpu->rB;
        break;
    case I_MRMOVQ:              /* 取数：只需要基址 */
        srcB = cpu->rB;
        break;
    case I_PUSHQ:               /* 压栈值来自 rA，栈指针隐式用 RSP */
        srcA = cpu->rA;
        srcB = RSP;
        break;
    case I_POPQ:                /* 地址 = 旧 rsp */
        srcA = RSP;
        break;
    case I_CALL:                /* 只需要旧 rsp 算新栈顶 */
        srcB = RSP;
        break;
    case I_RET:                 /* 地址 = 旧 rsp */
        srcA = RSP;
        break;
    default:                    /* halt/nop/irmovq/jXX 没有源寄存器 */
        break;
    }

    if (srcA != RNONE) cpu->valA = cpu->reg[srcA];
    if (srcB != RNONE) cpu->valB = cpu->reg[srcB];
}

void execute(CPU *cpu)
{
    /* TODO: 选择 ALU 操作数并计算 valE。OPq 更新 ZF、SF、OF。
       条件传送和跳转使用 check_cond 计算 cnd。使用无符号运算实现 64 位回绕。 */
    uint64_t a, b, result;

    cpu->valE = 0;
    cpu->cnd = 0;

    switch (cpu->icode) {
    case I_IRMOVQ:                  /* valE = 0 + valC */
        cpu->valE = cpu->valC;
        break;

    case I_RRMOVQ:                  /* rrmovq / cmovXX：valE = 0 + valA */
        cpu->valE = cpu->valA;
        cpu->cnd = check_cond(cpu, cpu->ifun);   /* ifun=0 时恒为 1 */
        break;

    case I_RMMOVQ:                  /* 有效地址 EA = valC + valB */
    case I_MRMOVQ:
        cpu->valE = cpu->valC + cpu->valB;
        break;

    case I_ALU: {
        a = cpu->valA;              /* ALU 的 A 口 */
        b = cpu->valB;              /* ALU 的 B 口 */

        switch (cpu->ifun) {
        case 0: /* addq */
            result = a + b;
            cpu->of = (int)(((a ^ result) & (b ^ result)) >> 63);
            break;
        case 1: /* subq：valE = valB - valA */
            result = b - a;
            cpu->of = (int)(((a ^ b) & (result ^ b)) >> 63);
            break;
        case 2: /* andq */
            result = a & b;
            cpu->of = 0;
            break;
        case 3: /* xorq */
            result = a ^ b;
            cpu->of = 0;
            break;
        default:
            result = 0;
            break;
        }

        cpu->valE = result;
        cpu->zf = (result == 0);
        cpu->sf = (int)(result >> 63);
        break;
    }

    case I_JMP:                     /* jmp / jXX：只算 cnd，valE 不用 */
        cpu->cnd = check_cond(cpu, cpu->ifun);
        break;

    case I_CALL:                    /* 栈指针 -8，压返回地址 */
    case I_PUSHQ:
        cpu->valE = cpu->valB - 8;
        break;

    case I_RET:                     /* 栈指针 +8，弹出返回地址 */
    case I_POPQ:
        cpu->valE = cpu->valA + 8;
        break;

    default:                        /* halt、nop：valE = 0 */
        break;
    }
}

void memory_stage(CPU *cpu)
{
    /* TODO: 根据指令访问内存。pushq 写入 valA，call 写入 valP。
       读取操作将结果写入 valM，使用 read_mem 和 write_mem 检查地址。 */
    cpu->valM = 0;

    switch (cpu->icode) {
    case I_RMMOVQ:                      /* 存数：mem[valE] = valA */
        write_mem(cpu, cpu->valE, 8, cpu->valA);
        break;

    case I_MRMOVQ:                      /* 取数：valM = mem[valE] */
        cpu->valM = read_mem(cpu, cpu->valE, 8);
        break;

    case I_PUSHQ:                       /* 压栈：mem[valE] = valA（压栈前的旧值） */
        write_mem(cpu, cpu->valE, 8, cpu->valA);
        break;

    case I_CALL:                        /* 压返回地址：mem[valE] = valP */
        write_mem(cpu, cpu->valE, 8, cpu->valP);
        break;

    case I_POPQ:                        /* 弹栈：valM = mem[valA]（旧 rsp） */
    case I_RET:
        cpu->valM = read_mem(cpu, cpu->valA, 8);
        break;

    default:                            /* halt/nop/irmovq/OPq/jXX/rrmovq 不访存 */
        break;
    }
}

void write_back(CPU *cpu)
{
    /* TODO: 选择 dstE、dstM 并写入寄存器。
       若两者均为 RSP，valM 应覆盖 valE。 */
    int dstE = RNONE;
    int dstM = RNONE;

    switch (cpu->icode) {
    case I_IRMOVQ:                  /* 立即数 -> rB */
    case I_ALU:                     /* 运算结果 -> rB */
        dstE = cpu->rB;
        break;

    case I_RRMOVQ:                  /* rrmovq/cmovXX：条件成立才写 */
        if (cpu->cnd) dstE = cpu->rB;
        break;

    case I_MRMOVQ:                  /* 内存读出的值 -> rA */
        dstM = cpu->rA;
        break;

    case I_PUSHQ:                   /* 栈指针回写 */
    case I_CALL:
    case I_RET:
        dstE = RSP;
        break;

    case I_POPQ:                    /* 既写栈指针，也写目的寄存器 */
        dstE = RSP;
        dstM = cpu->rA;
        break;

    default:                        /* halt/nop/jXX 不写寄存器 */
        break;
    }

    /* 先写 E 口，再写 M 口：两者都指向 RSP 时 valM 覆盖 valE */
    if (dstE != RNONE) cpu->reg[dstE] = cpu->valE;
    if (dstM != RNONE) cpu->reg[dstM] = cpu->valM;
}

void update_pc(CPU *cpu)
{
    /* TODO: 按 call、条件跳转、ret 或顺序执行选择下一条指令的地址。 */
    switch (cpu->icode) {
    case I_CALL:                    /* call：无条件跳到目标地址 */
        cpu->pc = cpu->valC;
        break;

    case I_JMP:                     /* jmp/jXX：条件成立取目标，否则顺序执行 */
        cpu->pc = cpu->cnd ? cpu->valC : cpu->valP;
        break;

    case I_RET:                     /* ret：返回地址来自 memory 阶段读出的 valM */
        cpu->pc = cpu->valM;
        break;

    default:                        /* halt/nop/数据传送/OPq/栈操作/jXX已覆盖：pc = valP */
        cpu->pc = cpu->valP;
        break;
    }
}
