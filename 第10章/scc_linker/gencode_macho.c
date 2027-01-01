// 《自己动手写编译器、链接器》配套源代码
// macOS x86_64 Mach-O 后端代码生成（方案二）
// 实现与 gencode.c 相同的语义栈接口，但直接生成 x86_64 机器码。

#include "scc.h"

int rsym;
int ind = 0;
int loc;
int func_begin_ind;
int func_ret_sub;
Symbol *sym_sec_rdata;
Symbol *sym_sec_data;
Operand opstack[OPSTACK_SIZE];
Operand *optop;

#define R_AX 0
#define R_CX 1
#define R_DX 2
#define R_BX 3
#define R_SP 4
#define R_BP 5
#define R_SI 6
#define R_DI 7
#define R_8  8
#define R_9  9
#define R_10 10
#define R_11 11

#define MACHO_PROLOG_SIZE 16
#define MAX_TEMP_SLOTS 256

static unsigned char slot_used[MAX_TEMP_SLOTS + 1];

void gen_byte(char c)
{
    int ind1 = ind + 1;
    if (ind1 > sec_text->data_allocated)
        section_realloc(sec_text, ind1);
    sec_text->data[ind] = c;
    ind = ind1;
}

static void ensure_text(int need)
{
    if (need > sec_text->data_allocated)
        section_realloc(sec_text, need);
}

static int alloc_temp_slot(void)
{
    int i;
    for (i = 1; i <= MAX_TEMP_SLOTS; i++) {
        if (!slot_used[i]) {
            slot_used[i] = 1;
            return i;
        }
    }
    error("Mach-O 后端临时槽耗尽");
    return 0;
}

void macho_release_operand_slot(Operand *opd)
{
    if (opd && opd->slot > 0 && opd->slot <= MAX_TEMP_SLOTS) {
        slot_used[opd->slot] = 0;
        opd->slot = 0;
    }
}


static void emit_store_slot(int slot, int reg);

void macho_capture_operand(Operand *opd)
{
    int reg;
    if (!opd)
        return;
    reg = opd->r;
    if (reg >= 0 && reg < REG_ANY) {
        if (opd->slot == 0)
            opd->slot = alloc_temp_slot();
        emit_store_slot(opd->slot, reg);
        opd->r = SC_TEMP;
    }
}

static int slot_disp(int slot)
{
    return -8 * slot;
}

static void emit_byte(unsigned char c)
{
    gen_byte((char)c);
}

static void emit_u32(unsigned int v)
{
    emit_byte(v & 0xff);
    emit_byte((v >> 8) & 0xff);
    emit_byte((v >> 16) & 0xff);
    emit_byte((v >> 24) & 0xff);
}

static void emit_u64(unsigned long long v)
{
    int i;
    for (i = 0; i < 8; i++)
        emit_byte((unsigned char)((v >> (i * 8)) & 0xff));
}

static void put_u32_at(int off, unsigned int v)
{
    ensure_text(off + 4);
    sec_text->data[off + 0] = (char)(v & 0xff);
    sec_text->data[off + 1] = (char)((v >> 8) & 0xff);
    sec_text->data[off + 2] = (char)((v >> 16) & 0xff);
    sec_text->data[off + 3] = (char)((v >> 24) & 0xff);
}

static unsigned char *emit_rex(int w, int reg, int index, int rm)
{
    (void)index;
    int need = w || (reg >= 8) || (rm >= 8);
    unsigned char rex = 0;
    if (!need)
        return NULL;
    rex = 0x40;
    if (w)
        rex |= 8;
    if (reg >= 8)
        rex |= 4;
    if (rm >= 8)
        rex |= 1;
    emit_byte(rex);
    return NULL;
}

/* emit ModR/M + SIB + displacement for [base + disp] memory operand */
static void emit_mem_operand(int reg_field, int base, int disp)
{
    int mod, rm = base & 7;
    int fit8 = (disp >= -128 && disp <= 127);
    if (base == R_SP) {
        mod = (disp == 0) ? 0 : (fit8 ? 1 : 2);
        emit_byte((mod << 6) | ((reg_field & 7) << 3) | 4);
        emit_byte(0x24); /* SIB: scale=0, index=none(4), base=rsp(4) */
        if (mod == 1)
            emit_byte((unsigned char)disp);
        else if (mod == 2)
            emit_u32((unsigned int)disp);
        return;
    }
    if (disp == 0 && rm != 5)
        mod = 0;
    else if (fit8)
        mod = 1;
    else
        mod = 2;
    if (disp == 0 && rm == 5)
        mod = 1;
    emit_byte((mod << 6) | ((reg_field & 7) << 3) | rm);
    if (rm == 4)
        emit_byte(0x24);
    if (mod == 1)
        emit_byte((unsigned char)disp);
    else if (mod == 2)
        emit_u32((unsigned int)disp);
}

static void emit_modrm_reg(int reg_field, int rm_reg)
{
    emit_byte(0xC0 | ((reg_field & 7) << 3) | (rm_reg & 7));
}

/* mov dst, src (64-bit) */
static void emit_mov_rr(int dst, int src)
{
    if (dst == src)
        return;
    emit_rex(1, src, 0, dst);
    emit_byte(0x89);
    emit_modrm_reg(src, dst);
}

/* movabs reg, imm64 */
static void emit_mov_imm64(int reg, unsigned long long val)
{
    emit_rex(1, 0, 0, reg);
    emit_byte((unsigned char)(0xB8 + (reg & 7)));
    emit_u64(val);
}

static void emit_mov_imm64_reloc(int reg, Symbol *sym, int addend)
{
    int start = ind;
    int field;
    emit_rex(1, 0, 0, reg);
    emit_byte((unsigned char)(0xB8 + (reg & 7)));
    field = ind;
    emit_u64(0);
    if (sym)
        coffreloc_add_addend(sec_text, sym, field, SCC_RELOC_ABS64, addend);
}

static void emit_lea(int reg, int base, int disp)
{
    emit_rex(1, reg, 0, base);
    emit_byte(0x8D);
    emit_mem_operand(reg, base, disp);
}

/* load [base+disp] into reg with width 1/2/4/8; sign or zero extend to 64 */
static void emit_load_mem_typed(int reg, int base, int disp, int size, int is_unsigned)
{
    if (size == 8) {
        emit_rex(1, reg, 0, base);
        emit_byte(0x8B);
        emit_mem_operand(reg, base, disp);
    } else if (size == 4) {
        if (is_unsigned) {
            emit_rex(0, reg, 0, base);
            emit_byte(0x8B); /* mov r32, r/m32 (zero-extends to 64) */
        } else {
            emit_rex(1, reg, 0, base);
            emit_byte(0x63); /* movsxd r64, r/m32 */
        }
        emit_mem_operand(reg, base, disp);
    } else if (size == 2) {
        emit_rex(is_unsigned ? 0 : 1, reg, 0, base);
        emit_byte(0x0F);
        emit_byte(is_unsigned ? 0xB7 : 0xBF); /* movzx/movsx r64, r/m16 */
        emit_mem_operand(reg, base, disp);
    } else {
        emit_rex(is_unsigned ? 0 : 1, reg, 0, base);
        emit_byte(0x0F);
        emit_byte(is_unsigned ? 0xB6 : 0xBE); /* movzx/movsx r64, r/m8 */
        emit_mem_operand(reg, base, disp);
    }
}

static void emit_load_mem(int reg, int base, int disp, int size)
{
    emit_load_mem_typed(reg, base, disp, size, 0);
}

/* extend/truncate low width bytes of reg to 64 bits, signed or unsigned */
static void emit_extend_reg(int reg, int size, int is_unsigned)
{
    if (size == 8)
        return;
    if (size == 4) {
        if (is_unsigned) {
            emit_rex(0, reg, 0, reg);
            emit_byte(0x89); /* mov r32, r32 (zero-extends to rax) */
        } else {
            emit_rex(1, reg, 0, reg);
            emit_byte(0x63); /* movsxd r64, r32 */
        }
        emit_modrm_reg(reg, reg);
    } else if (size == 2) {
        emit_rex(is_unsigned ? 0 : 1, reg, 0, reg);
        emit_byte(0x0F);
        emit_byte(is_unsigned ? 0xB7 : 0xBF); /* movzx/movsx r64, r16 */
        emit_modrm_reg(reg, reg);
    } else {
        emit_rex(is_unsigned ? 0 : 1, reg, 0, reg);
        emit_byte(0x0F);
        emit_byte(is_unsigned ? 0xB6 : 0xBE); /* movzx/movsx r64, r8 */
        emit_modrm_reg(reg, reg);
    }
}

/* store reg low width bytes to [base+disp] */
static void emit_store_mem(int base, int disp, int size, int reg)
{
    if (size == 8) {
        emit_rex(1, reg, 0, base);
        emit_byte(0x89);
        emit_mem_operand(reg, base, disp);
    } else if (size == 4) {
        emit_rex(0, reg, 0, base);
        emit_byte(0x89);
        emit_mem_operand(reg, base, disp);
    } else if (size == 2) {
        emit_byte(0x66);
        emit_rex(0, reg, 0, base);
        emit_byte(0x89);
        emit_mem_operand(reg, base, disp);
    } else {
        emit_rex(0, reg, 0, base);
        emit_byte(0x88);
        emit_mem_operand(reg, base, disp);
    }
}

static void emit_load_mem8(int reg, int base, int disp)
{
    emit_rex(0, reg, 0, base);
    emit_byte(0x8A);
    emit_mem_operand(reg, base, disp);
}

static void emit_store_mem8(int base, int disp, int reg)
{
    emit_rex(0, reg, 0, base);
    emit_byte(0x88);
    emit_mem_operand(reg, base, disp);
}

static void emit_add_rr(int dst, int src)
{
    emit_rex(1, src, 0, dst);
    emit_byte(0x01);
    emit_modrm_reg(src, dst);
}

static void emit_sub_rr(int dst, int src)
{
    emit_rex(1, src, 0, dst);
    emit_byte(0x29);
    emit_modrm_reg(src, dst);
}

static void emit_cmp_rr(int lhs, int rhs)
{
    /* cmp lhs, rhs */
    emit_rex(1, rhs, 0, lhs);
    emit_byte(0x39);
    emit_modrm_reg(rhs, lhs);
}

static void emit_imul(int dst, int src)
{
    emit_rex(1, dst, 0, src);
    emit_byte(0x0F);
    emit_byte(0xAF);
    emit_modrm_reg(dst, src);
}

static void emit_cqo(void)
{
    emit_byte(0x48);
    emit_byte(0x99);
}

static void emit_idiv(int reg)
{
    emit_rex(1, 0, 0, reg);
    emit_byte(0xF7);
    emit_byte(0xF8 | (reg & 7)); /* /7 */
}

static void emit_div(int reg)
{
    emit_rex(1, 0, 0, reg);
    emit_byte(0xF7);
    emit_byte(0xF0 | (reg & 7)); /* /6 */
}

static void emit_xor_edx_edx(void)
{
    emit_byte(0x31);
    emit_byte(0xD2);
}

static void emit_shr_cl(int dst, int is_unsigned)
{
    emit_rex(1, 0, 0, dst);
    emit_byte(0xD3);
    emit_byte(is_unsigned ? 0xE8 : 0xF8); /* shr / sar r/m64, cl */
}

static void emit_test_rr(int reg)
{
    emit_rex(1, reg, 0, reg);
    emit_byte(0x85);
    emit_modrm_reg(reg, reg);
}

static void emit_neg(int reg)
{
    emit_rex(1, 0, 0, reg);
    emit_byte(0xF7);
    emit_byte(0xD8 | (reg & 7)); /* /3 */
}

static void emit_push(int reg)
{
    if (reg >= 8)
        emit_byte(0x41); /* REX.B */
    emit_byte((unsigned char)(0x50 + (reg & 7)));
}

static void emit_pop(int reg)
{
    if (reg >= 8)
        emit_byte(0x41);
    emit_byte((unsigned char)(0x58 + (reg & 7)));
}

static void emit_sub_rsp(int val)
{
    if (val == 0)
        return;
    emit_rex(1, 0, 0, R_SP);
    emit_byte(0x81);
    emit_byte(0xEC); /* sub rsp, imm32 */
    emit_u32((unsigned int)val);
}

static void emit_add_rsp(int val)
{
    if (val == 0)
        return;
    emit_rex(1, 0, 0, R_SP);
    emit_byte(0x81);
    emit_byte(0xC4); /* add rsp, imm32 */
    emit_u32((unsigned int)val);
}

static void emit_xor_eax_eax(void)
{
    emit_byte(0x31);
    emit_byte(0xC0);
}

static void emit_call_reg(int reg)
{
    emit_rex(0, 0, 0, reg);
    emit_byte(0xFF);
    emit_byte(0xD0 | (reg & 7));
}

static void emit_setcc_rax(int cc)
{
    emit_byte(0x0F);
    emit_byte((unsigned char)cc);
    emit_byte(0xC0); /* setcc al */
    emit_byte(0x0F);
    emit_byte(0xB6);
    emit_byte(0xC0); /* movzx eax, al */
}

static void emit_setcc_reg(int cc, int reg)
{
    emit_rex(0, 0, 0, reg);
    emit_byte(0x0F);
    emit_byte((unsigned char)cc);
    emit_modrm_reg(0, reg);
    emit_rex(0, reg, 0, reg);
    emit_byte(0x0F);
    emit_byte(0xB6);
    emit_modrm_reg(reg, reg);
}

static void emit_inc(int reg)
{
    emit_rex(1, 0, 0, reg);
    emit_byte(0xFF);
    emit_byte(0xC0 | (reg & 7));
}

static void emit_dec(int reg)
{
    emit_rex(1, 0, 0, reg);
    emit_byte(0xFF);
    emit_byte(0xC8 | (reg & 7));
}

static int type_bytes(Type *t)
{
    int bt = t->t & T_BTYPE;
    if (bt == T_PTR || bt == T_FUNC || bt == T_STRUCT || bt == T_UNION || bt == T_LONG || bt == T_DOUBLE)
        return 8;
    if (bt == T_INT || bt == T_FLOAT)
        return 4;
    if (bt == T_SHORT)
        return 2;
    return 1;
}

static int type_is_unsigned(Type *t)
{
    return (t->t & T_QUNSIGNED) != 0;
}

static void emit_load_from_addr(int addr_reg, int dest_reg, Type *t)
{
    emit_load_mem_typed(dest_reg, addr_reg, 0, type_bytes(t), type_is_unsigned(t));
}

static void emit_store_to_addr(int addr_reg, int val_reg, Type *t)
{
    emit_store_mem(addr_reg, 0, type_bytes(t), val_reg);
}

static void emit_load_slot(int slot, int reg)
{
    emit_load_mem(reg, R_BP, slot_disp(slot), 8);
}

static void emit_store_slot(int slot, int reg)
{
    emit_store_mem(R_BP, slot_disp(slot), 8, reg);
}

static void emit_get_addr_to_reg(Operand *opd, int reg)
{
    int v = opd->r & SC_VALMASK;
    if (v == SC_TEMP) {
        if (opd->slot == 0) {
            error("Mach-O 后端: 动态左值缺少临时槽");
        }
        emit_load_slot(opd->slot, reg);
        return;
    }
    if (v == SC_LOCAL) {
        emit_lea(reg, R_BP, opd->value);
        return;
    }
    if (v == SC_GLOBAL) {
        if (opd->r & SC_SYM) {
            emit_mov_imm64_reloc(reg, opd->sym, opd->value);
        } else {
            emit_mov_imm64(reg, (unsigned long long)(long long)opd->value);
        }
        return;
    }
    if (v <= 7) {
        emit_mov_rr(reg, v);
        return;
    }
    error("Mach-O 后端: 无效左值存储类型 0x%x", opd->r);
}

static void emit_get_value_to_reg(Operand *opd, int reg)
{
    int v = opd->r & SC_VALMASK;
    if (opd->r & SC_LVAL) {
        emit_get_addr_to_reg(opd, R_10);
        emit_load_from_addr(R_10, reg, &opd->type);
        return;
    }
    if (v == SC_TEMP) {
        emit_load_slot(opd->slot, reg);
        return;
    }
    if (v <= 7) {
        emit_mov_rr(reg, v);
        return;
    }
    if (v == SC_GLOBAL) {
        if (opd->r & SC_SYM) {
            emit_mov_imm64_reloc(reg, opd->sym, opd->value);
        } else {
            emit_mov_imm64(reg, (unsigned long long)(long long)opd->value);
        }
        return;
    }
    if (v == SC_LOCAL) {
        emit_lea(reg, R_BP, opd->value);
        return;
    }
    if (opd->slot > 0) {
        emit_load_slot(opd->slot, reg);
        return;
    }
    error("Mach-O 后端: 无法读取操作数 0x%x", opd->r);
}

static void ensure_value_slot(Operand *opd)
{
    /* 动态左值（SC_TEMP|SC_LVAL）的槽里存的是地址，必须解引用后才可参与运算 */
    if ((opd->r & (SC_VALMASK | SC_LVAL)) == SC_TEMP && opd->slot > 0)
        return;
    if (opd->slot == 0)
        opd->slot = alloc_temp_slot();
    emit_get_value_to_reg(opd, R_AX);
    emit_store_slot(opd->slot, R_AX);
    opd->r = SC_TEMP;
}

/* emit a forward jmp rel32 whose displacement field doubles as chain link */
int gen_jmpforward(int t)
{
    int f;
    emit_byte(0xE9);
    f = ind;
    emit_byte(0); emit_byte(0); emit_byte(0); emit_byte(0);
    put_u32_at(f, (unsigned int)t);
    return f;
}

void gen_jmpbackword(int a)
{
    int f;
    emit_byte(0xE9);
    f = ind;
    emit_u32((unsigned int)(a - (f + 4)));
}

int gen_jcc(int t)
{
    int f, cc;
    emit_get_value_to_reg(optop, R_AX);
    operand_pop();
    emit_test_rr(R_AX);
    /* jump when condition is false: jz */
    cc = 0x84;
    emit_byte(0x0F);
    emit_byte((unsigned char)cc);
    f = ind;
    emit_byte(0); emit_byte(0); emit_byte(0); emit_byte(0);
    put_u32_at(f, (unsigned int)t);
    return f;
}

void backpatch(int t, int a)
{
    while (t) {
        int n = 0;
        ensure_text(t + 4);
        memcpy(&n, sec_text->data + t, 4);
        put_u32_at(t, (unsigned int)(a - t - 4));
        t = n;
    }
}

Type *pointed_type(Type *t)
{
    return &t->ref->type;
}

static int pointed_size(Type *t)
{
    int align;
    return type_size(pointed_type(t), &align);
}

static void common_arith_type(Type *t1, Type *t2, int op, int *width, int *is_unsigned)
{
    int b1 = t1->t & T_BTYPE;
    int b2 = t2->t & T_BTYPE;
    int l1, l2, u1, u2;
    if (op == TK_SHL || op == TK_SHR) {
        l1 = (b1 == T_LONG) || (t1->t & T_QLONGLONG);
        *width = l1 ? 8 : 4;
        *is_unsigned = (b1 == T_INT || l1) && type_is_unsigned(t1);
        return;
    }
    l1 = (b1 == T_LONG) || (t1->t & T_QLONGLONG);
    l2 = (b2 == T_LONG) || (t2->t & T_QLONGLONG);
    u1 = type_is_unsigned(t1);
    u2 = type_is_unsigned(t2);
    if (l1 || l2) {
        *width = 8;
        *is_unsigned = (l1 && u1) || (l2 && u2);
    } else {
        *width = 4;
        *is_unsigned = (b1 == T_INT && u1) || (b2 == T_INT && u2);
    }
}

static void gen_opi(int op, int is_unsigned, int width)
{
    Operand *lhs = optop - 1;
    Operand *rhs = optop;
    int cc = 0;
    int is_shift = (op == TK_SHL || op == TK_SHR);
    int is_cmp = (op >= TK_EQ && op <= TK_GEQ);
    int is_logical = (op == TK_AND_AND || op == TK_OR_OR);

    ensure_value_slot(lhs);
    ensure_value_slot(rhs);
    emit_load_slot(lhs->slot, R_AX);
    emit_load_slot(rhs->slot, R_CX);

    if (is_shift) {
        emit_extend_reg(R_AX, width, is_unsigned);
    } else {
        emit_extend_reg(R_AX, width, is_unsigned);
        emit_extend_reg(R_CX, width, is_unsigned);
    }

    switch (op) {
    case TK_PLUS:
        emit_add_rr(R_AX, R_CX);
        break;
    case TK_MINUS:
        emit_sub_rr(R_AX, R_CX);
        break;
    case TK_STAR:
        emit_imul(R_AX, R_CX);
        break;
    case TK_DIVIDE:
    case TK_MOD:
        if (is_unsigned) {
            emit_xor_edx_edx();
            emit_div(R_CX);
        } else {
            emit_cqo();
            emit_idiv(R_CX);
        }
        if (op == TK_MOD)
            emit_mov_rr(R_AX, R_DX);
        break;
    case TK_AND:
        emit_rex(1, R_CX, 0, R_AX);
        emit_byte(0x21);
        emit_modrm_reg(R_CX, R_AX);
        break;
    case TK_OR:
        emit_rex(1, R_CX, 0, R_AX);
        emit_byte(0x09);
        emit_modrm_reg(R_CX, R_AX);
        break;
    case TK_XOR:
        emit_rex(1, R_CX, 0, R_AX);
        emit_byte(0x31);
        emit_modrm_reg(R_CX, R_AX);
        break;
    case TK_SHL:
        emit_rex(1, 0, 0, R_AX);
        emit_byte(0xD3);
        emit_byte(0xE0);
        break;
    case TK_SHR:
        emit_shr_cl(R_AX, is_unsigned);
        break;
    case TK_AND_AND:
        emit_test_rr(R_AX);
        emit_setcc_rax(0x95);
        emit_test_rr(R_CX);
        emit_setcc_reg(0x95, R_DX);
        emit_rex(1, R_DX, 0, R_AX);
        emit_byte(0x21);
        emit_modrm_reg(R_DX, R_AX);
        break;
    case TK_OR_OR:
        emit_test_rr(R_AX);
        emit_setcc_rax(0x95);
        emit_test_rr(R_CX);
        emit_setcc_reg(0x95, R_DX);
        emit_rex(1, R_DX, 0, R_AX);
        emit_byte(0x09);
        emit_modrm_reg(R_DX, R_AX);
        break;
    case TK_EQ:  cc = 0x94; break; /* sete */
    case TK_NEQ: cc = 0x95; break; /* setne */
    case TK_LT:  cc = is_unsigned ? 0x92 : 0x9C; break; /* setb / setl */
    case TK_LEQ: cc = is_unsigned ? 0x96 : 0x9E; break; /* setbe / setle */
    case TK_GT:  cc = is_unsigned ? 0x97 : 0x9F; break; /* seta / setg */
    case TK_GEQ: cc = is_unsigned ? 0x93 : 0x9D; break; /* setae / setge */
    default:
        error("Mach-O 后端: 不支持的二元运算符 %d", op);
        break;
    }

    if (cc) {
        emit_cmp_rr(R_AX, R_CX);
        emit_setcc_rax(cc);
    } else if (!is_cmp && !is_logical) {
        emit_extend_reg(R_AX, width, is_unsigned);
    }

    emit_store_slot(lhs->slot, R_AX);
    lhs->r = SC_TEMP;
    operand_pop();
}

void gen_op(int op)
{
    int u, bt1, bt2, width, is_unsigned;
    int llflag = 0;
    Type type1;

    bt1 = optop[-1].type.t & T_BTYPE;
    bt2 = optop[0].type.t & T_BTYPE;

    if (bt1 == T_PTR || bt2 == T_PTR) {
        if (op >= TK_EQ && op <= TK_GEQ) {
            gen_opi(op, 1, 8);
            optop->type.t = T_INT;
        } else if (bt1 == T_PTR && bt2 == T_PTR) {
            if (op != TK_MINUS)
                error("两个指针只能进行关系或减法运算");
            u = pointed_size(&optop[-1].type);
            gen_opi(op, 0, 8);
            optop->type.t = T_INT;
            operand_push(&int_type, SC_GLOBAL, u);
            gen_op(TK_DIVIDE);
        } else {
            if (op != TK_MINUS && op != TK_PLUS)
                error("指针只能进行关系或加减运算");
            if (bt2 == T_PTR)
                operand_swap();
            type1 = optop[-1].type;
            operand_push(&int_type, SC_GLOBAL, pointed_size(&optop[-1].type));
            gen_op(TK_STAR);
            gen_opi(op, 0, 8);
            optop->type = type1;
        }
    } else {
        llflag = (optop[-1].type.t | optop[0].type.t) & T_QLONGLONG;
        common_arith_type(&optop[-1].type, &optop[0].type, op, &width, &is_unsigned);
        gen_opi(op, is_unsigned, width);
        if (op >= TK_EQ && op <= TK_GEQ) {
            optop->type.t = T_INT;
        } else if (width == 8) {
            optop->type.t = T_LONG | llflag | (is_unsigned ? T_QUNSIGNED : 0);
        } else {
            optop->type.t = T_INT | (is_unsigned ? T_QUNSIGNED : 0);
        }
    }
}

void gen_cast(Type *ct)
{
    int bt = ct->t & T_BTYPE;
    if (bt == T_VOID || bt == T_STRUCT || bt == T_UNION ||
        bt == T_FLOAT || bt == T_DOUBLE || bt == T_FUNC) {
        optop->type = *ct;
        return;
    }
    ensure_value_slot(optop);
    emit_load_slot(optop->slot, R_AX);
    emit_extend_reg(R_AX, type_bytes(ct), type_is_unsigned(ct));
    emit_store_slot(optop->slot, R_AX);
    optop->r = SC_TEMP;
    optop->type = *ct;
}

int load_1(int rc, Operand *opd)
{
    (void)rc;
    if (opd->slot == 0)
        opd->slot = alloc_temp_slot();
    emit_get_value_to_reg(opd, R_AX);
    emit_store_slot(opd->slot, R_AX);
    opd->r = SC_TEMP;
    return R_AX;
}

void macho_capture_return(Operand *opd)
{
    if (opd->slot == 0)
        opd->slot = alloc_temp_slot();
    emit_store_slot(opd->slot, R_AX);
    opd->r = SC_TEMP;
    opd->sym = NULL;
}


void gen_push_lvalue_value(void)
{
    Operand src = *optop;
    int slot = alloc_temp_slot();
    emit_get_value_to_reg(&src, R_AX);
    emit_store_slot(slot, R_AX);
    operand_push(&src.type, SC_TEMP, 0);
    optop->slot = slot;
}

void gen_incdec_lvalue(int delta, int is_post)
{
    Operand *opd = optop;
    Type type = opd->type;
    int step = delta;
    int old_slot = 0;
    if ((type.t & T_BTYPE) == T_PTR)
        step = delta * pointed_size(&type);
    emit_get_value_to_reg(opd, R_AX);
    if (is_post)
    {
        old_slot = alloc_temp_slot();
        emit_store_slot(old_slot, R_AX);
    }
    emit_mov_imm64(R_CX, (unsigned long long)(long long)step);
    emit_add_rr(R_AX, R_CX);
    emit_get_addr_to_reg(opd, R_10);
    emit_store_to_addr(R_10, R_AX, &type);
    if (is_post)
    {
        opd->slot = old_slot;
    }
    else
    {
        int slot = alloc_temp_slot();
        emit_store_slot(slot, R_AX);
        opd->slot = slot;
    }
    opd->r = SC_TEMP;
    opd->sym = NULL;
}

void store0_1(void)
{
    Operand *lhs = optop - 1;
    Operand *rhs = optop;

    load_1(R_AX, rhs);
    /* load_1 leaves the value in RAX and in rhs->slot */
    emit_get_addr_to_reg(lhs, R_10);
    emit_store_to_addr(R_10, R_AX, &lhs->type);

    operand_swap();
    operand_pop();
}

static const int arg_regs[6] = { R_DI, R_SI, R_DX, R_CX, R_8, R_9 };

static CoffSym *find_csym_for_symbol(Symbol *s)
{
    char *name;
    int idx;
    if (!s)
        return NULL;
    if (s->c > 0 && sec_symtab && s->c * (int)sizeof(CoffSym) <= sec_symtab->data_offset)
        return &((CoffSym *)sec_symtab->data)[s->c];
    name = ((TkWord *)tktable.data[s->v])->spelling;
    idx = coffsym_search(sec_symtab, name);
    if (idx == 0)
        return NULL;
    return &((CoffSym *)sec_symtab->data)[idx];
}

void gen_invoke(int nb_args)
{
    Operand *func = optop - nb_args;
    Operand *args_base = func + 1;
    int i, nreg, stack_args, pad;
    int is_direct_text = 0;
    int is_external = 0;
    CoffSym *cs = NULL;

    nreg = nb_args < 6 ? nb_args : 6;
    stack_args = nb_args > 6 ? nb_args - 6 : 0;
    pad = stack_args & 1;

    if (pad)
        emit_sub_rsp(8);

    for (i = nb_args - 1; i >= 6; i--) {
        emit_get_value_to_reg(&args_base[i], R_AX);
        emit_push(R_AX);
    }

    for (i = 0; i < nreg; i++)
        emit_get_value_to_reg(&args_base[i], arg_regs[i]);

    /* SysV: al = number of vector registers used (0) */
    emit_xor_eax_eax();

    if (func->r & SC_SYM) {
        cs = find_csym_for_symbol(func->sym);
        if (cs && cs->Section == sec_text->index) {
            is_direct_text = 1;
        } else if (!cs || cs->Section == IMAGE_SYM_UNDEFINED) {
            is_external = 1;
        }
    }

    if (is_direct_text) {
        int field;
        emit_byte(0xE8);
        field = ind;
        emit_byte(0); emit_byte(0); emit_byte(0); emit_byte(0);
        coffreloc_add_addend(sec_text, func->sym, field, SCC_RELOC_PCREL32, 0);
    } else if (is_external) {
        int field;
        if (output_type == OUTPUT_OBJ) {
            /* Mach-O 目标文件：外部函数使用普通 PC-relative call，由链接器生成 stub */
            emit_byte(0xE8);
            field = ind;
            emit_byte(0); emit_byte(0); emit_byte(0); emit_byte(0);
            coffreloc_add_addend(sec_text, func->sym, field, SCC_RELOC_PCREL32, 0);
        } else {
            emit_byte(0xFF);
            emit_byte(0x15); /* call qword ptr [rip+disp32] */
            field = ind;
            emit_byte(0); emit_byte(0); emit_byte(0); emit_byte(0);
            coffreloc_add_addend(sec_text, func->sym, field, SCC_RELOC_GOTPCREL, 0);
        }
    } else {
        emit_get_value_to_reg(func, R_11);
        emit_call_reg(R_11);
    }

    /* Normalize narrow integer return values in RAX so 64-bit comparisons see sign. */
    {
        Type *rt = NULL;
        if ((func->type.t & T_BTYPE) == T_FUNC && func->type.ref)
            rt = &func->type.ref->type;
        else if ((func->type.t & T_BTYPE) == T_PTR &&
                 (pointed_type(&func->type)->t & T_BTYPE) == T_FUNC &&
                 pointed_type(&func->type)->ref)
            rt = &pointed_type(&func->type)->ref->type;
        if (rt) {
            int rbt = rt->t & T_BTYPE;
            if (rbt != T_FLOAT && rbt != T_DOUBLE && rbt != T_STRUCT &&
                rbt != T_UNION && rbt != T_VOID && rbt != T_FUNC) {
                emit_extend_reg(R_AX, type_bytes(rt), type_is_unsigned(rt));
            }
        }
    }

    if (stack_args + pad)
        emit_add_rsp(8 * (stack_args + pad));

    for (i = 0; i < nb_args; i++)
        operand_pop();
    operand_pop(); /* function operand */
}

void gen_prolog(Type *func_type)
{
    Symbol *sym;
    Symbol *ps;
    int param_count = 0;
    int p_index[64];
    int p_offset[64];
    int p_width[64];
    int i;
    int align, size;

    memset(slot_used, 0, sizeof(slot_used));
    loc = -8 * MAX_TEMP_SLOTS;
    func_begin_ind = ind;
    func_ret_sub = 0;
    ind += MACHO_PROLOG_SIZE;
    ensure_text(ind);

    sym = func_type->ref;
    for (ps = sym->next; ps != NULL && param_count < 64; ps = ps->next) {
        size = type_size(&ps->type, &align);
        if (((ps->type.t & T_BTYPE) == T_STRUCT || (ps->type.t & T_BTYPE) == T_UNION))
            size = 8;
        if (align < 1)
            align = 1;
        loc = -calc_align(-(loc - size), align);
        p_index[param_count] = param_count;
        p_offset[param_count] = loc;
        p_width[param_count] = ((ps->type.t & T_BTYPE) == T_STRUCT || (ps->type.t & T_BTYPE) == T_UNION) ? 8 : type_bytes(&ps->type);
        p_width[param_count] = size > 0 ? p_width[param_count] : 1;
        if ((ps->v & ~SC_PARAMS) != 0)
            sym_push(ps->v & ~SC_PARAMS, &ps->type, SC_LOCAL | SC_LVAL, loc);
        param_count++;
    }

    for (i = 0; i < param_count; i++) {
        int width = p_width[i];
        if (width <= 0)
            width = 1;
        if (i < 6) {
            emit_store_mem(R_BP, p_offset[i], width, arg_regs[i]);
        } else {
            emit_load_mem(R_AX, R_BP, 16 + 8 * (i - 6), 8);
            emit_store_mem(R_BP, p_offset[i], width, R_AX);
        }
    }
}

void gen_epilog(void)
{
    int frame = calc_align(-loc, 16);
    unsigned char *p;
    int i;

    /* mov rsp, rbp; pop rbp; ret */
    emit_byte(0x48);
    emit_byte(0x89);
    emit_byte(0xEC);
    emit_pop(R_BP);
    emit_byte(0xC3);

    ensure_text(func_begin_ind + MACHO_PROLOG_SIZE);
    p = (unsigned char *)(sec_text->data + func_begin_ind);
    p[0] = 0x55;             /* push rbp */
    p[1] = 0x48; p[2] = 0x89; p[3] = 0xE5; /* mov rbp, rsp */
    p[4] = 0x48; p[5] = 0x81; p[6] = 0xEC; /* sub rsp, imm32 */
    p[7] = (unsigned char)(frame & 0xff);
    p[8] = (unsigned char)((frame >> 8) & 0xff);
    p[9] = (unsigned char)((frame >> 16) & 0xff);
    p[10] = (unsigned char)((frame >> 24) & 0xff);
    for (i = 11; i < MACHO_PROLOG_SIZE; i++)
        p[i] = 0x90;
}

void init_variable(Type *type, Section *sec, int c, int v)
{
    int bt;
    void *ptr;

    (void)v;
    if (sec) {
        if ((optop->r & (SC_VALMASK | SC_LVAL)) != SC_GLOBAL)
            error("全局变量必须用常量初始化");
        bt = type->t & T_BTYPE;
        ptr = sec->data + c;
        if (bt == T_PTR) {
            if (optop->r & SC_SYM) {
                memset(ptr, 0, 8);
                coffreloc_add_addend(sec, optop->sym, c, SCC_RELOC_ABS64, optop->value);
            } else {
                *(long long *)ptr = (long long)optop->value;
            }
        } else if (bt == T_CHAR) {
            *(char *)ptr = (char)optop->value;
        } else if (bt == T_SHORT) {
            *(short *)ptr = (short)optop->value;
        } else if (bt == T_LONG || bt == T_DOUBLE) {
            *(long long *)ptr = (long long)optop->value;
        } else if (bt == T_FLOAT) {
            *(int *)ptr = optop->value;
        } else {
            if (optop->r & SC_SYM) {
                memset(ptr, 0, 8);
                coffreloc_add_addend(sec, optop->sym, c, SCC_RELOC_ABS64, optop->value);
            } else {
                *(int *)ptr = optop->value;
            }
        }
        operand_pop();
    } else {
        bt = type->t & T_BTYPE;
        if ((type->t & T_ARRAY) || bt == T_STRUCT || bt == T_UNION) {
            int align, count, loop_start;
            if (type->t & T_ARRAY) {
                count = type->ref->c;
                type_size(type, &align);
            } else {
                count = type_size(type, &align);
            }
            if (count < 0)
                count = 0;
            if (count > 0) {
                int addr_ready = 0;
                /* source address/value -> RAX, dest local address -> RCX, count -> RDX */
                if (optop->r & SC_LVAL) {
                    emit_get_addr_to_reg(optop, R_AX);
                    addr_ready = 1;
                } else if ((optop->r & SC_VALMASK) == SC_TEMP && optop->slot > 0) {
                    emit_lea(R_AX, R_BP, slot_disp(optop->slot));
                    addr_ready = 1;
                }
                if (!addr_ready)
                    emit_get_value_to_reg(optop, R_AX);
                emit_lea(R_CX, R_BP, c);
                emit_mov_imm64(R_DX, (unsigned long long)(long long)count);
                loop_start = ind;
                emit_load_mem8(R_11, R_AX, 0);
                emit_store_mem8(R_CX, 0, R_11);
                emit_inc(R_AX);
                emit_inc(R_CX);
                emit_dec(R_DX);
                /* jnz loop_start: 0F 85 rel32 */
                emit_byte(0x0F);
                emit_byte(0x85);
                {
                    int f = ind;
                    int disp = loop_start - (f + 4);
                    emit_u32((unsigned int)disp);
                }
            }
            operand_pop();
        } else {
            operand_push(type, SC_LOCAL | SC_LVAL, c);
            operand_swap();
            store0_1();
            operand_pop();
        }
    }
}

Section *allocate_storage(Type *type, int r, int has_init, int v, int *addr)
{
    int size, align;
    Section *sec = NULL;
    size = type_size(type, &align);

    if (size < 0) {
        if (type->t & T_ARRAY && (type->ref->type.t & T_BTYPE) == T_CHAR) {
            type->ref->c = strlen((char *)tkstr.data) + 1;
            size = type_size(type, &align);
        } else {
            error("类型尺寸未知");
        }
    }

    if ((r & SC_VALMASK) == SC_LOCAL) {
        loc = -calc_align(-(loc - size), align);
        *addr = loc;
    } else {
        if (has_init == 1)
            sec = sec_data;
        else if (has_init == 2)
            sec = sec_rdata;
        else
            sec = sec_bss;

        sec->data_offset = calc_align(sec->data_offset, align);
        *addr = sec->data_offset;
        sec->data_offset += size;

        if ((sec == sec_data || sec == sec_rdata) &&
            sec->data_offset > sec->data_allocated)
            section_realloc(sec, sec->data_offset);

        if (v == 0) {
            operand_push(type, SC_GLOBAL | SC_SYM, *addr);
            optop->sym = (sec == sec_data) ? sym_sec_data : sym_sec_rdata;
        }
    }
    return sec;
}
