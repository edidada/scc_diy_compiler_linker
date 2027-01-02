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
#define R_15 15

#define MACHO_PROLOG_SIZE 16
#define MAX_TEMP_SLOTS 256

static unsigned char slot_used[MAX_TEMP_SLOTS + 1];
static Type cur_func_ret_type;
int scc_call_sret_addr = 0;
int scc_va_base_off = 0;
static int cur_sret_off = 0;
static int cur_va_base_off = 0;
static int cur_func_variadic = 0;

#define X_TMP 14
#define X_SCRATCH 15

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
    return -8 * (slot + 1);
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

static CoffSym *find_csym_for_symbol(Symbol *s);
static void emit_add_imm(int reg, int imm);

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

/* Load the address of a symbol.  External data in a Mach-O executable must
 * come through a dyld-bound GOT slot, like external function calls. */
static void emit_symbol_addr(int reg, Symbol *sym, int addend)
{
    if (sym && output_type != OUTPUT_OBJ) {
        CoffSym *cs = find_csym_for_symbol(sym);
        if (!cs || cs->Section == IMAGE_SYM_UNDEFINED) {
            int field;
            emit_rex(1, reg, 0, 0);
            emit_byte(0x8B);
            emit_byte((unsigned char)(0x05 | ((reg & 7) << 3)));
            field = ind;
            emit_u32(0);
            coffreloc_add_addend(sec_text, sym, field, SCC_RELOC_GOTPCREL, 0);
            if (addend)
                emit_add_imm(reg, addend);
            return;
        }
    }
    emit_mov_imm64_reloc(reg, sym, addend);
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
        /* 8-bit register fields 4..7 require a REX prefix to select SPL/BPL/SIL/DIL. */
        if (reg >= 4 || base >= 8) {
            unsigned char rex = 0x40;
            if (reg >= 8) rex |= 0x04;
            if (base >= 8) rex |= 0x01;
            emit_byte(rex);
        }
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

static void emit_add_imm(int reg, int imm)
{
    emit_rex(1, 0, 0, reg);
    emit_byte(0x81);
    emit_byte(0xC0 | (reg & 7)); /* add r/m64, imm32 (/0) */
    emit_u32((unsigned int)imm);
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
    if (bt == T_LDOUBLE)
        return 16;
    if (bt == T_SHORT)
        return 2;
    return 1;
}

static void emit_load_slot(int slot, int reg);
static void emit_get_addr_to_reg(Operand *opd, int reg);
static void emit_get_value_to_reg(Operand *opd, int reg);
static void emit_convert_rax_bits(Type *from, Type *to);

static int type_is_unsigned(const Type *t)
{
    return (t->t & (T_QUNSIGNED | T_QBOOL)) != 0;
}

static int is_aggregate_bt(int bt)
{
    return bt == T_STRUCT || bt == T_UNION;
}

static int is_aggregate_type(const Type *t)
{
    return is_aggregate_bt(t->t & T_BTYPE);
}

static int va_slot_size(Type *t)
{
    int align, size = type_size(t, &align);
    if (size < 16)
        size = 16;
    return (size + 15) & ~15;
}

static int stack_arg_bytes(Type *t)
{
    return ((t->t & T_BTYPE) == T_LDOUBLE) ? 16 : 8;
}

static void double_bits_to_x87(unsigned long long bits, unsigned char out[16])
{
    unsigned long long frac = bits & ((1ULL << 52) - 1);
    unsigned long long sig = 0;
    int exp = (int)((bits >> 52) & 0x7ff);
    int sign = (int)((bits >> 63) & 1);
    unsigned int e15 = 0;
    int i;
    memset(out, 0, 16);
    if (exp == 0x7ff) {
        e15 = 0x7fff;
        sig = (1ULL << 63) | (frac << 11);
    } else if (exp == 0) {
        if (frac == 0) {
            e15 = sign ? 0x8000 : 0;
            sig = 0;
        } else {
            int p = 0;
            unsigned long long tmp = frac;
            while ((tmp >>= 1) != 0)
                p++;
            sig = frac << (63 - p);
            e15 = (unsigned int)(15309 + p);
            if (sign)
                e15 |= 0x8000;
        }
    } else {
        e15 = (unsigned int)(exp + 15360);
        sig = (1ULL << 63) | (frac << 11);
        if (sign)
            e15 |= 0x8000;
    }
    for (i = 0; i < 8; i++)
        out[i] = (unsigned char)((sig >> (i * 8)) & 0xff);
    out[8] = (unsigned char)(e15 & 0xff);
    out[9] = (unsigned char)((e15 >> 8) & 0xff);
}

static int is_ldouble_bt(int bt)
{
    return bt == T_LDOUBLE;
}

static int ldouble_alloc_temp(void)
{
    Type t;
    int addr = 0;
    t.t = T_LDOUBLE;
    t.ref = NULL;
    t.align = 0;
    allocate_storage(&t, SC_LOCAL, 0, 0, &addr);
    return addr;
}

static void emit_store_imm64_mem(int base, int disp, unsigned long long val)
{
    emit_mov_imm64(R_AX, val);
    emit_store_mem(base, disp, 8, R_AX);
}

/* x87 memory/register helpers. T_LDOUBLE storage is 16 bytes holding the
 * 80-bit x87 representation followed by 6 padding bytes. */
static void emit_x87_mem_op(int opcode, int reg_field, int base, int disp)
{
    emit_rex(0, 0, 0, base);
    emit_byte((unsigned char)opcode);
    emit_mem_operand(reg_field, base, disp);
}

static void emit_x87_fld_m80(int base, int disp)
{
    emit_x87_mem_op(0xDB, 5, base, disp);
}

static void emit_x87_fstp_m80(int base, int disp)
{
    emit_x87_mem_op(0xDB, 7, base, disp);
}

static void emit_x87_fld_m64(int base, int disp)
{
    emit_x87_mem_op(0xDD, 0, base, disp);
}

static void emit_x87_fstp_m64(int base, int disp)
{
    emit_x87_mem_op(0xDD, 3, base, disp);
}

static void emit_x87_faddp(void)
{
    emit_byte(0xDE);
    emit_byte(0xC1);
}

static void emit_x87_fmulp(void)
{
    emit_byte(0xDE);
    emit_byte(0xC9);
}

static void emit_x87_fsubp(void)
{
    emit_byte(0xDE);
    emit_byte(0xE9);
}

static void emit_x87_fdivp(void)
{
    emit_byte(0xDE);
    emit_byte(0xF9);
}

static void emit_x87_fucomip_pop(void)
{
    /* fucomip %st(1), %st: compare st(0) with st(1), set EFLAGS, pop st(0). */
    emit_byte(0xDF);
    emit_byte(0xE9);
}

static void emit_x87_fstp_st0(void)
{
    emit_byte(0xDD);
    emit_byte(0xD8);
}

static int emit_materialize_x87_bits(unsigned long long dbits)
{
    unsigned char x87[16];
    unsigned long long lo, hi;
    int addr = ldouble_alloc_temp();
    double_bits_to_x87(dbits, x87);
    memcpy(&lo, x87, 8);
    memcpy(&hi, x87 + 8, 8);
    emit_store_imm64_mem(R_15, addr, lo);
    emit_store_imm64_mem(R_15, addr + 8, hi);
    return addr;
}

static int emit_materialize_ldouble_operand(Operand *opd)
{
    return emit_materialize_x87_bits((unsigned long long)opd->value);
}

static void emit_get_value_to_reg(Operand *opd, int reg);

/* Push an operand as an x87 extended-precision value. */
static void emit_ldouble_load(Operand *opd)
{
    int bt = opd->type.t & T_BTYPE;
    Type dbl;
    dbl.t = T_DOUBLE;
    dbl.ref = NULL;
    dbl.align = 0;
    if (is_ldouble_bt(bt)) {
        int v = opd->r & SC_VALMASK;
        if ((opd->r & SC_LVAL) || v == SC_LOCAL ||
            (v == SC_GLOBAL && (opd->r & SC_SYM))) {
            emit_get_addr_to_reg(opd, R_10);
            emit_x87_fld_m80(R_10, 0);
        } else {
            int addr = emit_materialize_ldouble_operand(opd);
            emit_x87_fld_m80(R_15, addr);
        }
        return;
    }
    emit_get_value_to_reg(opd, R_AX);
    emit_convert_rax_bits(&opd->type, &dbl);
    {
        int slot = alloc_temp_slot();
        emit_store_slot(slot, R_AX);
        emit_x87_fld_m64(R_BP, slot_disp(slot));
        slot_used[slot] = 0;
    }
}

static void emit_ldouble_to_double_rax(Operand *opd)
{
    int slot;
    emit_ldouble_load(opd);
    slot = alloc_temp_slot();
    emit_x87_fstp_m64(R_BP, slot_disp(slot));
    emit_load_slot(slot, R_AX);
    slot_used[slot] = 0;
}

static void emit_convert_ldouble_to_type_rax(Operand *opd, Type *target)
{
    Type dbl;
    dbl.t = T_DOUBLE;
    dbl.ref = NULL;
    dbl.align = 0;
    emit_ldouble_to_double_rax(opd);
    emit_convert_rax_bits(&dbl, target);
}

static int emit_nonldouble_to_ldouble_local(Operand *opd)
{
    int slot, addr;
    Type dbl;
    dbl.t = T_DOUBLE;
    dbl.ref = NULL;
    dbl.align = 0;
    emit_get_value_to_reg(opd, R_AX);
    emit_convert_rax_bits(&opd->type, &dbl);
    slot = alloc_temp_slot();
    emit_store_slot(slot, R_AX);
    addr = ldouble_alloc_temp();
    emit_x87_fld_m64(R_BP, slot_disp(slot));
    slot_used[slot] = 0;
    emit_x87_fstp_m80(R_15, addr);
    return addr;
}

static void emit_copy_bytes(int src_reg, int dst_reg, int count)
{
    int loop_start, jz_disp;
    if (count <= 0)
        return;
    emit_mov_imm64(R_DX, (unsigned long long)(long long)count);
    loop_start = ind;
    emit_load_mem8(R_AX, src_reg, 0);
    emit_store_mem8(dst_reg, 0, R_AX);
    emit_inc(src_reg);
    emit_inc(dst_reg);
    emit_dec(R_DX);
    emit_byte(0x0F);
    emit_byte(0x85); /* jnz loop_start */
    jz_disp = ind;
    emit_u32((unsigned int)(loop_start - (jz_disp + 4)));
    (void)jz_disp;
}

static void emit_struct_addr_to_reg(Operand *opd, int reg)
{
    int v = opd->r & SC_VALMASK;
    if (opd->r & SC_LVAL) {
        emit_get_addr_to_reg(opd, reg);
        return;
    }
    if (v == SC_TEMP && opd->slot > 0) {
        emit_load_slot(opd->slot, reg);
        return;
    }
    if (v == SC_LOCAL) {
        emit_lea(reg, R_15, opd->value);
        return;
    }
    if ((opd->type.t & T_BTYPE) == T_LDOUBLE) {
        int addr = emit_materialize_ldouble_operand(opd);
        emit_lea(reg, R_15, addr);
        return;
    }
    emit_get_value_to_reg(opd, reg);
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
        emit_lea(reg, R_15, opd->value);
        return;
    }
    if (v == SC_GLOBAL) {
        if (opd->r & SC_SYM) {
            emit_symbol_addr(reg, opd->sym, opd->value);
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

static void emit_shl_imm(int reg, int imm)
{
    if (!imm)
        return;
    emit_rex(1, 0, 0, reg);
    emit_byte(0xC1);
    emit_byte((unsigned char)(0xE0 | (reg & 7)));
    emit_byte((unsigned char)imm);
}

static void emit_shr_imm(int reg, int imm)
{
    if (!imm)
        return;
    emit_rex(1, 0, 0, reg);
    emit_byte(0xC1);
    emit_byte((unsigned char)(0xE8 | (reg & 7)));
    emit_byte((unsigned char)imm);
}

static void emit_sar_imm(int reg, int imm)
{
    if (!imm)
        return;
    emit_rex(1, 0, 0, reg);
    emit_byte(0xC1);
    emit_byte((unsigned char)(0xF8 | (reg & 7)));
    emit_byte((unsigned char)imm);
}

static void emit_and_imm(int reg, unsigned int imm)
{
    emit_rex(1, 0, 0, reg);
    emit_byte(0x81);
    emit_byte((unsigned char)(0xE0 | (reg & 7)));
    emit_u32(imm);
}

static void emit_or_rr(int dst, int src)
{
    emit_rex(1, src, 0, dst);
    emit_byte(0x09);
    emit_modrm_reg(src, dst);
}

static void emit_and_rr(int dst, int src)
{
    emit_rex(1, src, 0, dst);
    emit_byte(0x21);
    emit_modrm_reg(src, dst);
}

/* Load a bit-field from [addr_reg]: read only the bytes containing the field,
 * then shift/mask/sign-extend according to width and signedness. */
static void emit_bitfield_load(int addr_reg, Type *t, int width, int bit_offset, int dest_reg)
{
    int total, nbytes, nlow, i;
    int is_unsigned = type_is_unsigned(t);
    if (width <= 0) {
        emit_load_from_addr(addr_reg, dest_reg, t);
        return;
    }
    total = bit_offset + width;
    nbytes = (total + 7) / 8;
    nlow = nbytes > 8 ? 8 : nbytes;
    for (i = nlow - 1; i >= 0; i--) {
        if (i == nlow - 1) {
            emit_load_mem_typed(R_AX, addr_reg, i, 1, 1);
        } else {
            emit_shl_imm(R_AX, 8);
            emit_load_mem_typed(R_CX, addr_reg, i, 1, 1);
            emit_or_rr(R_AX, R_CX);
        }
    }
    if (bit_offset)
        emit_shr_imm(R_AX, bit_offset);
    if (nbytes > 8) {
        int k;
        for (k = 8; k < nbytes; k++) {
            emit_load_mem_typed(R_CX, addr_reg, k, 1, 1);
            emit_shl_imm(R_CX, 64 - bit_offset + (k - 8) * 8);
            emit_or_rr(R_AX, R_CX);
        }
    }
    if (width < 64) {
        emit_mov_imm64(R_CX, (1ULL << width) - 1ULL);
        emit_and_rr(R_AX, R_CX);
        if (!is_unsigned) {
            emit_shl_imm(R_AX, 64 - width);
            emit_sar_imm(R_AX, 64 - width);
        }
    }
    if (dest_reg != R_AX)
        emit_mov_rr(dest_reg, R_AX);
}

/* Store low 'width' bits of val_reg into a bit-field at [base+0].
 * Only bytes touched by the field are read-modify-written. */
static void emit_bitfield_store(int base, int val_reg, int width, int bit_offset)
{
    int total, nbytes, i, consumed;
    if (width <= 0)
        return;
    total = bit_offset + width;
    nbytes = (total + 7) / 8;
    consumed = 0;
    for (i = 0; i < nbytes; i++) {
        int start = (i == 0) ? bit_offset : 0;
        int nbits = 8 - start;
        unsigned int mask;
        if (nbits > width - consumed)
            nbits = width - consumed;
        if (nbits <= 0)
            break;
        mask = ((unsigned int)((1U << nbits) - 1U)) << start;
        emit_load_mem_typed(R_CX, base, i, 1, 1);
        emit_and_imm(R_CX, (~mask) & 0xFFU);
        emit_mov_rr(R_DX, val_reg);
        if (consumed)
            emit_shr_imm(R_DX, consumed);
        if (start)
            emit_shl_imm(R_DX, start);
        emit_and_imm(R_DX, mask);
        emit_or_rr(R_CX, R_DX);
        emit_store_mem8(base, i, R_CX);
        consumed += nbits;
    }
}

static void emit_get_value_to_reg(Operand *opd, int reg)
{
    int v = opd->r & SC_VALMASK;
    if ((opd->r & SC_LVAL) && opd->bit_width > 0) {
        emit_get_addr_to_reg(opd, R_10);
        emit_bitfield_load(R_10, &opd->type, opd->bit_width,
                           opd->bit_offset, reg);
        return;
    }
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
            emit_symbol_addr(reg, opd->sym, opd->value);
        } else {
            emit_mov_imm64(reg, (unsigned long long)(long long)opd->value);
        }
        return;
    }
    if (v == SC_LOCAL) {
        emit_lea(reg, R_15, opd->value);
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

static int is_float_bt(int bt)
{
    return bt == T_FLOAT || bt == T_DOUBLE;
}

static int is_float_type(const Type *t)
{
    return is_float_bt(t->t & T_BTYPE);
}

/* Emit SSE instruction with legacy prefix, optional REX.W, 0F opcode and ModRM reg/rm. */
static void emit_sse_rr(int prefix, int opcode, int w, int reg, int rm)
{
    if (prefix)
        emit_byte((unsigned char)prefix);
    emit_rex(w, reg, 0, rm);
    emit_byte(0x0F);
    emit_byte((unsigned char)opcode);
    emit_modrm_reg(reg, rm);
}

static void emit_rax_bits_to_xmm(int xmm, int is_float)
{
    /* movd/movq xmm, rax */
    emit_sse_rr(0x66, 0x6E, is_float ? 0 : 1, xmm, R_AX);
}

static void emit_xmm_to_rax_bits(int xmm, int is_float)
{
    /* movd/movq rax, xmm */
    emit_sse_rr(0x66, 0x7E, is_float ? 0 : 1, xmm, R_AX);
}

static void emit_sse_binop(int opcode, int prefix, int dst, int src)
{
    emit_sse_rr(prefix, opcode, 0, dst, src);
}

static void emit_ucomi(int is_single, int left, int right)
{
    emit_sse_rr(is_single ? 0 : 0x66, 0x2E, 0, left, right);
}

/* Normalize RAX to the C _Bool representation 0 or 1. */
static void emit_bool_normalize_rax(void)
{
    emit_test_rr(R_AX);
    emit_byte(0x0F);
    emit_byte(0x95); /* setne al */
    emit_modrm_reg(0, R_AX);
    emit_byte(0x0F);
    emit_byte(0xB6); /* movzx eax, al */
    emit_modrm_reg(R_AX, R_AX);
}

/* Convert raw scalar bits in RAX from one C arithmetic type to another.
 * Floating values are represented as raw IEEE bits in the low 32/64 bits. */
static void emit_convert_rax_bits(Type *from, Type *to)
{
    int fb = from->t & T_BTYPE;
    int tb = to->t & T_BTYPE;
    int f_from = is_float_bt(fb);
    int f_to = is_float_bt(tb);
    int to_w = type_bytes(to);

    if (to->t & T_QBOOL) {
        if (f_from) {
            /* -0.0 is false; every other bit pattern (including NaN) is true. */
            emit_mov_imm64(R_CX, (fb == T_FLOAT) ? 0x7fffffffULL
                                                : 0x7fffffffffffffffULL);
            emit_byte(0x48);
            emit_byte(0x21); /* and rax, rcx */
            emit_modrm_reg(R_CX, R_AX);
        }
        emit_bool_normalize_rax();
        return;
    }

    if (f_from && f_to) {
        if (fb == tb)
            return;
        emit_rax_bits_to_xmm(X_SCRATCH, fb == T_FLOAT);
        emit_sse_rr(fb == T_FLOAT ? 0xF3 : 0xF2, 0x5A, 0, X_SCRATCH, X_SCRATCH);
        emit_xmm_to_rax_bits(X_SCRATCH, tb == T_FLOAT);
        return;
    }
    if (f_from && !f_to) {
        emit_rax_bits_to_xmm(X_SCRATCH, fb == T_FLOAT);
        if (tb == T_LONG && type_is_unsigned(to) && to_w == 8) {
            int jae_disp, jmp_disp, slow, done;
            if (fb == T_FLOAT)
                emit_sse_rr(0xF3, 0x5A, 0, X_SCRATCH, X_SCRATCH);
            /* unsigned long long >= 2^63 adjustment */
            emit_mov_imm64(R_AX, 0x43E0000000000000ULL);
            emit_rax_bits_to_xmm(X_TMP, 0);
            emit_ucomi(0, X_SCRATCH, X_TMP);
            emit_byte(0x0F);
            emit_byte(0x83); /* jae slow */
            jae_disp = ind;
            emit_u32(0);
            emit_sse_rr(0xF2, 0x2C, 1, R_AX, X_SCRATCH);
            emit_byte(0xE9);
            jmp_disp = ind;
            emit_u32(0);
            slow = ind;
            put_u32_at(jae_disp, (unsigned int)(slow - (jae_disp + 4)));
            emit_sse_rr(0xF2, 0x5C, 0, X_SCRATCH, X_TMP);
            emit_sse_rr(0xF2, 0x2C, 1, R_AX, X_SCRATCH);
            emit_mov_imm64(R_11, 0x8000000000000000ULL);
            emit_add_rr(R_AX, R_11);
            done = ind;
            put_u32_at(jmp_disp, (unsigned int)(done - (jmp_disp + 4)));
            return;
        }
        /* Use a 32-bit destination for int/unsigned int targets, matching
         * x86 C ABI behavior for out-of-range float-to-int conversions. */
        emit_sse_rr(fb == T_FLOAT ? 0xF3 : 0xF2, 0x2C, to_w > 4 ? 1 : 0, R_AX, X_SCRATCH);
        emit_extend_reg(R_AX, to_w, type_is_unsigned(to));
        return;
    }
    if (!f_from && f_to) {
        if (type_bytes(from) == 8 && type_is_unsigned(from)) {
            /* Unsigned 64-bit to float/double: cvtsi2ss/sd treats RAX as signed.
             * For values >= 2^63, convert (x >> 1) | (x & 1) and double it,
             * preserving round-to-nearest-even. */
            int fast, slow, jdone;
            emit_test_rr(R_AX);
            emit_byte(0x0F);
            emit_byte(0x89); /* jns fast */
            slow = ind;
            emit_u32(0);
            emit_mov_rr(R_CX, R_AX);
            emit_byte(0x83);
            emit_byte(0xE0); /* and eax, 1 */
            emit_byte(0x01);
            emit_byte(0x48);
            emit_byte(0xD1); /* shr rcx, 1 */
            emit_byte(0xE9);
            emit_byte(0x48);
            emit_byte(0x09); /* or rax, rcx */
            emit_byte(0xC8);
            emit_sse_rr(tb == T_FLOAT ? 0xF3 : 0xF2, 0x2A, 1, X_SCRATCH, R_AX);
            emit_sse_rr(tb == T_FLOAT ? 0xF3 : 0xF2, 0x58, 0, X_SCRATCH, X_SCRATCH);
            emit_byte(0xE9);
            jdone = ind;
            emit_u32(0);
            fast = ind;
            put_u32_at(slow, (unsigned int)(fast - (slow + 4)));
            emit_sse_rr(tb == T_FLOAT ? 0xF3 : 0xF2, 0x2A, 1, X_SCRATCH, R_AX);
            put_u32_at(jdone, (unsigned int)(ind - (jdone + 4)));
            emit_xmm_to_rax_bits(X_SCRATCH, tb == T_FLOAT);
            return;
        }
        emit_extend_reg(R_AX, type_bytes(from), type_is_unsigned(from));
        emit_sse_rr(tb == T_FLOAT ? 0xF3 : 0xF2, 0x2A, 1, X_SCRATCH, R_AX);
        emit_xmm_to_rax_bits(X_SCRATCH, tb == T_FLOAT);
        return;
    }
    emit_extend_reg(R_AX, to_w, type_is_unsigned(to));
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

void gen_jmp_indirect(void)
{
    emit_get_value_to_reg(optop, R_AX);
    emit_byte(0xFF);
    emit_byte(0xE0); /* jmp *%rax */
    operand_pop();
}

int gen_jcc(int t)
{
    int f, cc;
    if ((optop->type.t & T_BTYPE) == T_LDOUBLE) {
        /* Convert a long double condition to _Bool (NaN is true, +-0 false). */
        emit_ldouble_load(optop);
        emit_byte(0xD9);
        emit_byte(0xEE); /* fldz */
        emit_byte(0xD9);
        emit_byte(0xC9); /* fxch %st(1) */
        emit_x87_fucomip_pop(); /* compare value with 0 */
        emit_x87_fstp_st0();
        emit_setcc_rax(0x95); /* setne al */
        emit_setcc_reg(0x9A, R_CX); /* setp cl */
        emit_rex(1, R_CX, 0, R_AX);
        emit_byte(0x09);
        emit_modrm_reg(R_CX, R_AX);
    } else {
        emit_get_value_to_reg(optop, R_AX);
    }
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

/* C 整型提升：先按位域宽度/基础类型提升到 int 或 unsigned int，
 * 再由常规算术转换合并两个操作数。 */
static void promote_int_type(const Type *t, int bit_width, int *width, int *is_unsigned)
{
    int bt = t->t & T_BTYPE;
    if (bit_width > 0) {
        if (bit_width < 32) {
            *width = 4;
            *is_unsigned = 0;
            return;
        }
        if (bit_width == 32) {
            *width = 4;
            *is_unsigned = 1;
            return;
        }
        *width = 8;
        *is_unsigned = type_is_unsigned(t) ? 1 : 0;
        return;
    }
    if (bt == T_CHAR || bt == T_SHORT) {
        *width = 4;
        *is_unsigned = 0;
        return;
    }
    if (bt == T_LONG || (t->t & T_QLONGLONG)) {
        *width = 8;
        *is_unsigned = type_is_unsigned(t) ? 1 : 0;
        return;
    }
    *width = 4;
    *is_unsigned = (bt == T_INT && type_is_unsigned(t)) ? 1 : 0;
}

static void common_arith_type(const Type *t1, int bw1, const Type *t2, int bw2,
                              int op, int *width, int *is_unsigned)
{
    int w1, w2, u1, u2;
    promote_int_type(t1, bw1, &w1, &u1);
    if (op == TK_SHL || op == TK_SHR) {
        *width = w1;
        *is_unsigned = u1;
        return;
    }
    promote_int_type(t2, bw2, &w2, &u2);
    if (w1 > w2) {
        *width = w1;
        *is_unsigned = u1;
    } else if (w2 > w1) {
        *width = w2;
        *is_unsigned = u2;
    } else {
        *width = w1;
        *is_unsigned = u1 || u2;
    }
}

static void emit_float_cmp_result(int op)
{
    switch (op) {
    case TK_EQ:
        /* Ordered equal: ZF=1 and PF=0. */
        emit_setcc_rax(0x94);
        emit_setcc_reg(0x9B, R_CX); /* setnp cl */
        emit_rex(1, R_CX, 0, R_AX);
        emit_byte(0x21);
        emit_modrm_reg(R_CX, R_AX);
        break;
    case TK_NEQ:
        /* Unordered or not equal: ZF=0 or PF=1. */
        emit_setcc_rax(0x95);
        emit_setcc_reg(0x9A, R_CX); /* setp cl */
        emit_rex(1, R_CX, 0, R_AX);
        emit_byte(0x09);
        emit_modrm_reg(R_CX, R_AX);
        break;
    case TK_LT:
        /* CF=1 and PF=0. */
        emit_setcc_rax(0x92);
        emit_setcc_reg(0x9B, R_CX);
        emit_rex(1, R_CX, 0, R_AX);
        emit_byte(0x21);
        emit_modrm_reg(R_CX, R_AX);
        break;
    case TK_LEQ:
        /* CF=1 or ZF=1, but ordered (PF=0). */
        emit_setcc_rax(0x96);
        emit_setcc_reg(0x9B, R_CX);
        emit_rex(1, R_CX, 0, R_AX);
        emit_byte(0x21);
        emit_modrm_reg(R_CX, R_AX);
        break;
    case TK_GT:  emit_setcc_rax(0x97); break;
    case TK_GEQ: emit_setcc_rax(0x93); break;
    default: break;
    }
}

static void gen_op_ldouble(int op)
{
    Operand *lhs = optop - 1;
    Operand *rhs = optop;
    if (op >= TK_EQ && op <= TK_GEQ) {
        /* Load rhs then lhs so st(0)=lhs, st(1)=rhs. */
        emit_ldouble_load(rhs);
        emit_ldouble_load(lhs);
        emit_x87_fucomip_pop();
        emit_x87_fstp_st0();
        emit_float_cmp_result(op);
        macho_release_operand_slot(lhs);
        {
            int slot = alloc_temp_slot();
            emit_store_slot(slot, R_AX);
            lhs->type = int_type;
            lhs->r = SC_TEMP;
            lhs->value = 0;
            lhs->slot = slot;
            lhs->sym = NULL;
            lhs->bit_width = 0;
        }
        operand_pop();
        return;
    }
    emit_ldouble_load(lhs);
    emit_ldouble_load(rhs);
    switch (op) {
    case TK_PLUS:   emit_x87_faddp(); break;
    case TK_MINUS:  emit_x87_fsubp(); break;
    case TK_STAR:   emit_x87_fmulp(); break;
    case TK_DIVIDE: emit_x87_fdivp(); break;
    default:
        error("长双精度运算不支持运算符 %d", op);
        break;
    }
    {
        int addr = ldouble_alloc_temp();
        emit_x87_fstp_m80(R_15, addr);
        macho_release_operand_slot(lhs);
        lhs->type.t = T_LDOUBLE;
        lhs->type.ref = NULL;
        lhs->type.align = 0;
        lhs->r = SC_LOCAL | SC_LVAL;
        lhs->value = addr;
        lhs->slot = 0;
        lhs->sym = NULL;
        lhs->bit_width = 0;
    }
    operand_pop();
}

static void gen_op_float(int op, Type *rt)
{
    Operand *lhs = optop - 1;
    Operand *rhs = optop;
    int rb = rt->t & T_BTYPE;
    int single = (rb == T_FLOAT);

    ensure_value_slot(lhs);
    ensure_value_slot(rhs);
    emit_load_slot(lhs->slot, R_AX);
    emit_convert_rax_bits(&lhs->type, rt);
    emit_rax_bits_to_xmm(0, single);
    emit_load_slot(rhs->slot, R_AX);
    emit_convert_rax_bits(&rhs->type, rt);
    emit_rax_bits_to_xmm(1, single);

    if (op >= TK_EQ && op <= TK_GEQ) {
        emit_ucomi(single, 0, 1);
        emit_float_cmp_result(op);
        lhs->type = int_type;
        lhs->r = SC_TEMP;
        lhs->sym = NULL;
    } else {
        int opcode;
        switch (op) {
        case TK_PLUS:   opcode = 0x58; break;
        case TK_MINUS:  opcode = 0x5C; break;
        case TK_STAR:   opcode = 0x59; break;
        case TK_DIVIDE: opcode = 0x5E; break;
        default:
            error("浮点运算不支持运算符 %d", op);
            opcode = 0x58;
            break;
        }
        emit_sse_binop(opcode, single ? 0xF3 : 0xF2, 0, 1);
        emit_xmm_to_rax_bits(0, single);
        lhs->type = *rt;
        lhs->r = SC_TEMP;
        lhs->sym = NULL;
    }
    lhs->bit_width = 0;
    emit_store_slot(lhs->slot, R_AX);
    operand_pop();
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

/* Fold symbolic address constants (global/static object address + integer
 * offset) during pointer arithmetic, member selection and subscripting.
 * Keeping the result as SC_GLOBAL|SC_SYM preserves a data relocation with
 * addend instead of materializing a runtime temporary value. */
static int op_is_addr_symbol(const Operand *opd)
{
    return (opd->r & (SC_VALMASK | SC_LVAL)) == SC_GLOBAL &&
           (opd->r & SC_SYM);
}

static int op_is_integer_constant(const Operand *opd)
{
    int bt = opd->type.t & T_BTYPE;
    if ((opd->r & (SC_VALMASK | SC_LVAL | SC_SYM)) != SC_GLOBAL)
        return 0;
    return bt == T_INT || bt == T_CHAR || bt == T_SHORT || bt == T_LONG;
}

static long long symbolic_addr_scale(const Type *type, long long value)
{
    if ((type->t & T_BTYPE) == T_PTR)
        return value * pointed_size((Type *)type);
    return value;
}

static int fold_symbolic_addr_binary(int op)
{
    Operand *lhs = optop - 1;
    Operand *rhs = optop;

    if (op == TK_PLUS && op_is_addr_symbol(lhs) &&
        op_is_integer_constant(rhs)) {
        lhs->value += symbolic_addr_scale(&lhs->type, rhs->value);
        operand_pop();
        return 1;
    }
    if (op == TK_PLUS && op_is_integer_constant(lhs) &&
        op_is_addr_symbol(rhs)) {
        long long off = symbolic_addr_scale(&rhs->type, lhs->value);
        Operand folded = *rhs;
        folded.value += off;
        operand_pop();
        *optop = folded;
        return 1;
    }
    if (op == TK_MINUS && op_is_addr_symbol(lhs) &&
        op_is_integer_constant(rhs)) {
        lhs->value -= symbolic_addr_scale(&lhs->type, rhs->value);
        operand_pop();
        return 1;
    }
    return 0;
}

void gen_op(int op)
{
    int u, bt1, bt2, width, is_unsigned;
    int llflag = 0;
    Type type1;

    bt1 = optop[-1].type.t & T_BTYPE;
    bt2 = optop[0].type.t & T_BTYPE;

    if (fold_symbolic_addr_binary(op))
        return;

    if (bt1 == T_LDOUBLE || bt2 == T_LDOUBLE) {
        gen_op_ldouble(op);
        return;
    }

    if (is_float_bt(bt1) || is_float_bt(bt2)) {
        int rb = (bt1 == T_DOUBLE || bt2 == T_DOUBLE) ? T_DOUBLE : T_FLOAT;
        Type rt = int_type;
        rt.t = rb;
        gen_op_float(op, &rt);
        return;
    }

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
            {
                Type *pt = pointed_type(&optop[-1].type);
                if (scc_type_has_vla(pt))
                    scc_push_type_size_operand(pt);
                else
                    operand_push(&int_type, SC_GLOBAL, pointed_size(&optop[-1].type));
            }
            gen_op(TK_STAR);
            gen_opi(op, 0, 8);
            optop->type = type1;
        }
    } else {
        llflag = (optop[-1].type.t | optop[0].type.t) & T_QLONGLONG;
        common_arith_type(&optop[-1].type, optop[-1].bit_width,
                          &optop[0].type, optop[0].bit_width,
                          op, &width, &is_unsigned);
        gen_opi(op, is_unsigned, width);
        if (op >= TK_EQ && op <= TK_GEQ) {
            optop->type.t = T_INT;
        } else if (width == 8) {
            optop->type.t = T_LONG | llflag | (is_unsigned ? T_QUNSIGNED : 0);
        } else {
            optop->type.t = T_INT | (is_unsigned ? T_QUNSIGNED : 0);
        }
        optop->bit_width = 0;
    }
}

void gen_cast(Type *ct)
{
    int bt = ct->t & T_BTYPE;
    Type old_type;
    Type dbl;
    int old_bt;
    if (bt == T_VOID || bt == T_STRUCT || bt == T_UNION || bt == T_FUNC) {
        optop->type = *ct;
        return;
    }
    old_type = optop->type;
    old_bt = old_type.t & T_BTYPE;
    if (old_bt != T_LDOUBLE && bt != T_LDOUBLE &&
        (optop->r & (SC_VALMASK | SC_LVAL)) == SC_GLOBAL &&
        (optop->r & SC_SYM) &&
        (bt == T_PTR || bt == T_LONG) &&
        ((old_type.t & T_BTYPE) == T_PTR ||
         (old_type.t & T_BTYPE) == T_LONG)) {
        optop->type = *ct;
        optop->bit_width = 0;
        return;
    }
    if (old_bt == T_LDOUBLE || bt == T_LDOUBLE) {
        if (old_bt == T_LDOUBLE && bt == T_LDOUBLE) {
            optop->type = *ct;
            optop->bit_width = 0;
            return;
        }
        dbl.t = T_DOUBLE;
        dbl.ref = NULL;
        dbl.align = 0;
        if (bt == T_LDOUBLE) {
            int slot, addr;
            emit_get_value_to_reg(optop, R_AX);
            emit_convert_rax_bits(&old_type, &dbl);
            slot = alloc_temp_slot();
            emit_store_slot(slot, R_AX);
            addr = ldouble_alloc_temp();
            emit_x87_fld_m64(R_BP, slot_disp(slot));
            slot_used[slot] = 0;
            emit_x87_fstp_m80(R_15, addr);
            macho_release_operand_slot(optop);
            optop->r = SC_LOCAL | SC_LVAL;
            optop->value = addr;
            optop->slot = 0;
            optop->sym = NULL;
        } else {
            int slot;
            emit_ldouble_to_double_rax(optop);
            emit_convert_rax_bits(&dbl, ct);
            macho_release_operand_slot(optop);
            slot = alloc_temp_slot();
            emit_store_slot(slot, R_AX);
            optop->r = SC_TEMP;
            optop->value = 0;
            optop->slot = slot;
            optop->sym = NULL;
        }
        optop->type = *ct;
        optop->bit_width = 0;
        return;
    }
    ensure_value_slot(optop);
    emit_load_slot(optop->slot, R_AX);
    emit_convert_rax_bits(&old_type, ct);
    emit_store_slot(optop->slot, R_AX);
    optop->r = SC_TEMP;
    optop->type = *ct;
    optop->bit_width = 0;
}

int load_1(int rc, Operand *opd)
{
    Type old_type = opd->type;
    if ((old_type.t & T_BTYPE) == T_LDOUBLE && (opd->r & SC_LVAL)) {
        int addr = ldouble_alloc_temp();
        emit_struct_addr_to_reg(opd, R_8);
        emit_lea(R_9, R_15, addr);
        emit_copy_bytes(R_8, R_9, 16);
        opd->r = SC_LOCAL;
        opd->value = addr;
        opd->slot = 0;
        opd->sym = NULL;
        return R_AX;
    }
    if (rc == REG_IRET && is_aggregate_type(&cur_func_ret_type)) {
        int align, size = type_size(&cur_func_ret_type, &align);
        emit_struct_addr_to_reg(opd, R_8);
        emit_load_mem(R_9, R_15, cur_sret_off, 8);
        emit_copy_bytes(R_8, R_9, size);
        emit_load_mem(R_AX, R_15, cur_sret_off, 8);
        opd->r = SC_TEMP;
        return R_AX;
    }
    if (opd->slot == 0)
        opd->slot = alloc_temp_slot();
    emit_get_value_to_reg(opd, R_AX);
    if (rc == REG_IRET) {
        emit_convert_rax_bits(&old_type, &cur_func_ret_type);
        emit_store_slot(opd->slot, R_AX);
        if (is_float_type(&cur_func_ret_type))
            emit_rax_bits_to_xmm(0, (cur_func_ret_type.t & T_BTYPE) == T_FLOAT);
    } else {
        emit_store_slot(opd->slot, R_AX);
    }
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
    if ((src.type.t & T_BTYPE) == T_LDOUBLE) {
        int addr = ldouble_alloc_temp();
        emit_struct_addr_to_reg(&src, R_8);
        emit_lea(R_9, R_15, addr);
        emit_copy_bytes(R_8, R_9, 16);
        operand_push(&src.type, SC_LOCAL | SC_LVAL, addr);
        return;
    }
    {
        int slot = alloc_temp_slot();
        emit_get_value_to_reg(&src, R_AX);
        emit_store_slot(slot, R_AX);
        operand_push(&src.type, SC_TEMP, 0);
        optop->slot = slot;
    }
}

void gen_incdec_lvalue(int delta, int is_post)
{
    Operand *opd = optop;
    Type type = opd->type;
    int bt = type.t & T_BTYPE;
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
    if (bt == T_FLOAT || bt == T_DOUBLE)
    {
        int single = (bt == T_FLOAT);
        emit_rax_bits_to_xmm(0, single);
        emit_mov_imm64(R_AX, single ? 0x3f800000ULL
                                    : 0x3ff0000000000000ULL);
        emit_rax_bits_to_xmm(1, single);
        emit_sse_binop(delta >= 0 ? 0x58 : 0x5C,
                       single ? 0xF3 : 0xF2, 0, 1);
        emit_xmm_to_rax_bits(0, single);
    }
    else
    {
        emit_mov_imm64(R_CX, (unsigned long long)(long long)step);
        emit_add_rr(R_AX, R_CX);
    }
    emit_get_addr_to_reg(opd, R_10);
    if (opd->bit_width > 0)
        emit_bitfield_store(R_10, R_AX, opd->bit_width, opd->bit_offset);
    else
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
    int lbt = lhs->type.t & T_BTYPE;
    int rbt = rhs->type.t & T_BTYPE;

    if ((is_aggregate_bt(lbt) && is_aggregate_bt(rbt)) ||
        (lbt == T_LDOUBLE && rbt == T_LDOUBLE)) {
        int align, size = type_size(&lhs->type, &align);
        emit_struct_addr_to_reg(rhs, R_8);
        emit_get_addr_to_reg(lhs, R_9);
        emit_copy_bytes(R_8, R_9, size);
    } else if (lbt == T_LDOUBLE || rbt == T_LDOUBLE) {
        Type dbl;
        dbl.t = T_DOUBLE;
        dbl.ref = NULL;
        dbl.align = 0;
        if (lbt == T_LDOUBLE) {
            int slot, addr;
            emit_get_value_to_reg(rhs, R_AX);
            emit_convert_rax_bits(&rhs->type, &dbl);
            slot = alloc_temp_slot();
            emit_store_slot(slot, R_AX);
            addr = ldouble_alloc_temp();
            emit_x87_fld_m64(R_BP, slot_disp(slot));
            slot_used[slot] = 0;
            emit_x87_fstp_m80(R_15, addr);
            emit_get_addr_to_reg(lhs, R_9);
            emit_lea(R_8, R_15, addr);
            emit_copy_bytes(R_8, R_9, 16);
        } else {
            emit_ldouble_to_double_rax(rhs);
            emit_convert_rax_bits(&dbl, &lhs->type);
            emit_get_addr_to_reg(lhs, R_10);
            emit_store_to_addr(R_10, R_AX, &lhs->type);
        }
    } else if (is_float_bt(lbt) || is_float_bt(rbt)) {
        Type old_rhs = rhs->type;
        emit_get_value_to_reg(rhs, R_AX);
        emit_convert_rax_bits(&old_rhs, &lhs->type);
        emit_get_addr_to_reg(lhs, R_10);
        emit_store_to_addr(R_10, R_AX, &lhs->type);
    } else {
        emit_get_value_to_reg(rhs, R_AX);
        if (lhs->type.t & T_QBOOL)
            emit_convert_rax_bits(&rhs->type, &lhs->type);
        emit_get_addr_to_reg(lhs, R_10);
        if (lhs->bit_width > 0)
            emit_bitfield_store(R_10, R_AX, lhs->bit_width, lhs->bit_offset);
        else
            emit_store_to_addr(R_10, R_AX, &lhs->type);
    }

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
    Symbol *s = NULL;
    Symbol *sa;
    int i, gp_used, sse_used = 0, stack_bytes = 0, pad;
    int is_direct_text = 0;
    int is_external = 0;
    CoffSym *cs = NULL;
    int gp_idx[256], sse_idx[256], stack_idx[256], in_va[256];
    Type pass_t[256];
    Type *ft = &func->type;
    int reserved_gp = 0, sret_reg = -1;
    int ret_sret = 0;
    int is_variadic_func = 0, use_va_buffer = 0, va_reg = -1, named_count = 0;
    int va_total = 0, va_off = 0;

    if (nb_args > 256)
        error("实参数量过多");
    if ((ft->t & T_BTYPE) == T_FUNC) {
        s = ft->ref;
        is_variadic_func = ((ft->t & T_QVARIADIC) != 0);
    } else if ((ft->t & T_BTYPE) == T_PTR) {
        Type *pt = pointed_type(ft);
        if ((pt->t & T_BTYPE) == T_FUNC) {
            s = pt->ref;
            is_variadic_func = ((pt->t & T_QVARIADIC) != 0);
        }
    }

    if (func->r & SC_SYM) {
        cs = find_csym_for_symbol(func->sym);
        if (cs && cs->Section == sec_text->index) {
            is_direct_text = 1;
        } else if (!cs || cs->Section == IMAGE_SYM_UNDEFINED) {
            is_external = 1;
        }
    }

    if (s && is_aggregate_type(&s->type)) {
        ret_sret = 1;
        sret_reg = reserved_gp++;
    }
    use_va_buffer = is_variadic_func && is_direct_text;
    if (use_va_buffer) {
        Symbol *q;
        va_reg = reserved_gp++;
        for (q = s ? s->next : NULL; q != NULL; q = q->next)
            named_count++;
    }
    gp_used = reserved_gp;
    sa = s ? s->next : NULL;
    for (i = 0; i < nb_args; i++) {
        Type at = args_base[i].type;
        int bt = at.t & T_BTYPE;
        int pbt;
        gp_idx[i] = -1;
        sse_idx[i] = -1;
        stack_idx[i] = -1;
        in_va[i] = 0;
        if (sa) {
            pass_t[i] = sa->type;
            if (sa->old_style == 2 && (pass_t[i].t & T_BTYPE) == T_FLOAT)
                pass_t[i].t = (pass_t[i].t & ~T_BTYPE) | T_DOUBLE;
            sa = sa->next;
        } else {
            pass_t[i] = at;
            if (bt == T_FLOAT)
                pass_t[i].t = (at.t & ~T_BTYPE) | T_DOUBLE;
        }
        pbt = pass_t[i].t & T_BTYPE;
        if (use_va_buffer && i >= named_count) {
            in_va[i] = 1;
            if (pbt == T_CHAR || pbt == T_SHORT)
                pass_t[i].t = (pass_t[i].t & ~T_BTYPE) | T_INT;
            va_total += va_slot_size(&pass_t[i]);
            continue;
        }
        if (pbt == T_LDOUBLE) {
            stack_idx[i] = stack_bytes;
            stack_bytes += 16;
        } else if (is_float_bt(pbt)) {
            if (sse_used < 8)
                sse_idx[i] = sse_used++;
            else {
                stack_idx[i] = stack_bytes;
                stack_bytes += 8;
            }
        } else {
            if (gp_used < 6)
                gp_idx[i] = gp_used++;
            else {
                stack_idx[i] = stack_bytes;
                stack_bytes += 8;
            }
        }
    }

    if (use_va_buffer && va_total > 0) {
        emit_sub_rsp(va_total);
        va_off = 0;
        for (i = 0; i < nb_args; i++) {
            Type at = args_base[i].type;
            int abt = at.t & T_BTYPE;
            if (!in_va[i])
                continue;
            if (is_aggregate_bt(abt) || abt == T_LDOUBLE) {
                int align, asize;
                if (abt == T_LDOUBLE)
                    asize = 16;
                else
                    asize = type_size(&at, &align);
                emit_struct_addr_to_reg(&args_base[i], R_8);
                emit_lea(R_9, R_SP, va_off);
                emit_copy_bytes(R_8, R_9, asize);
            } else {
                emit_get_value_to_reg(&args_base[i], R_AX);
                emit_convert_rax_bits(&at, &pass_t[i]);
                emit_store_mem(R_SP, va_off, 8, R_AX);
            }
            va_off += va_slot_size(&pass_t[i]);
        }
    }

    pad = stack_bytes & 15;
    if (pad)
        emit_sub_rsp(pad);

    for (i = nb_args - 1; i >= 0; i--) {
        if (stack_idx[i] >= 0) {
            int abt = args_base[i].type.t & T_BTYPE;
            int pbt = pass_t[i].t & T_BTYPE;
            if (is_aggregate_bt(abt)) {
                emit_struct_addr_to_reg(&args_base[i], R_AX);
                emit_push(R_AX);
            } else if (abt == T_LDOUBLE && pbt == T_LDOUBLE) {
                emit_struct_addr_to_reg(&args_base[i], R_9);
                emit_load_mem(R_AX, R_9, 8, 8);
                emit_push(R_AX);
                emit_load_mem(R_AX, R_9, 0, 8);
                emit_push(R_AX);
            } else if (abt == T_LDOUBLE) {
                emit_convert_ldouble_to_type_rax(&args_base[i], &pass_t[i]);
                emit_push(R_AX);
            } else if (pbt == T_LDOUBLE) {
                int ldaddr = emit_nonldouble_to_ldouble_local(&args_base[i]);
                emit_lea(R_9, R_15, ldaddr);
                emit_load_mem(R_AX, R_9, 8, 8);
                emit_push(R_AX);
                emit_load_mem(R_AX, R_9, 0, 8);
                emit_push(R_AX);
            } else {
                emit_get_value_to_reg(&args_base[i], R_AX);
                emit_convert_rax_bits(&args_base[i].type, &pass_t[i]);
                emit_push(R_AX);
            }
        }
    }

    for (i = 0; i < nb_args; i++) {
        int pbt = pass_t[i].t & T_BTYPE;
        int abt = args_base[i].type.t & T_BTYPE;
        if (in_va[i])
            continue;
        if (gp_idx[i] >= 0) {
            if (is_aggregate_bt(pbt) || is_aggregate_bt(abt) ||
                (abt == T_LDOUBLE && pbt == T_LDOUBLE))
                emit_struct_addr_to_reg(&args_base[i], R_AX);
            else if (abt == T_LDOUBLE)
                emit_convert_ldouble_to_type_rax(&args_base[i], &pass_t[i]);
            else {
                emit_get_value_to_reg(&args_base[i], R_AX);
                emit_convert_rax_bits(&args_base[i].type, &pass_t[i]);
            }
            emit_mov_rr(arg_regs[gp_idx[i]], R_AX);
        } else if (sse_idx[i] >= 0) {
            if (abt == T_LDOUBLE) {
                Type dbl;
                dbl.t = T_DOUBLE;
                dbl.ref = NULL;
                dbl.align = 0;
                emit_ldouble_to_double_rax(&args_base[i]);
                emit_convert_rax_bits(&dbl, &pass_t[i]);
            } else {
                emit_get_value_to_reg(&args_base[i], R_AX);
                emit_convert_rax_bits(&args_base[i].type, &pass_t[i]);
            }
            emit_rax_bits_to_xmm(sse_idx[i], pbt == T_FLOAT);
        }
    }

    if (ret_sret) {
        emit_lea(R_AX, R_15, scc_call_sret_addr);
        emit_mov_rr(arg_regs[sret_reg], R_AX);
    }
    if (use_va_buffer) {
        emit_lea(arg_regs[va_reg], R_SP, pad + stack_bytes);
    }

    /* SysV: al = number of vector registers used */
    emit_mov_imm64(R_AX, (unsigned long long)sse_used);

    if (is_direct_text) {
        int field;
        emit_byte(0xE8);
        field = ind;
        emit_byte(0); emit_byte(0); emit_byte(0); emit_byte(0);
        coffreloc_add_addend(sec_text, func->sym, field, SCC_RELOC_PCREL32, 0);
    } else if (is_external) {
        int field;
        if (output_type == OUTPUT_OBJ) {
            /* Mach-O/ELF 目标文件：外部函数使用普通 PC-relative call，由链接器生成 stub */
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

    if (s) {
        Type *rt = &s->type;
        int rbt = rt->t & T_BTYPE;
        if (is_float_bt(rbt)) {
            emit_xmm_to_rax_bits(0, rbt == T_FLOAT);
        } else if (!is_aggregate_bt(rbt) && rbt != T_VOID && rbt != T_FUNC && rbt != T_LDOUBLE) {
            emit_extend_reg(R_AX, type_bytes(rt), type_is_unsigned(rt));
        }
    }

    if (va_total + pad + stack_bytes)
        emit_add_rsp(va_total + pad + stack_bytes);

    for (i = 0; i < nb_args; i++)
        operand_pop();
    operand_pop(); /* function operand */
}

void gen_prolog(Type *func_type)
{
    Symbol *sym;
    Symbol *ps;
    int param_count = 0;
    int p_offset[64];
    int p_width[64];
    int p_size[64];
    int p_bt[64];
    int p_kind[64];
    int p_reg[64];
    int p_stack_off[64];
    int p_is_struct[64];
    int p_old_double[64];
    int gp_used, sse_used = 0, stack_bytes = 0;
    int i;
    int align, size, alloc_size;
    int reserved_gp = 0, sret_gp = -1, va_gp = -1;

    memset(slot_used, 0, sizeof(slot_used));
    loc = 0;
    func_begin_ind = ind;
    func_ret_sub = 0;
    ind += MACHO_PROLOG_SIZE;
    ensure_text(ind);

    sym = func_type->ref;
    cur_func_ret_type = sym->type;
    cur_func_variadic = ((func_type->t & T_QVARIADIC) != 0);
    cur_sret_off = 0;
    cur_va_base_off = 0;
    scc_va_base_off = 0;

    if (is_aggregate_type(&cur_func_ret_type)) {
        loc = calc_align(loc, 8);
        cur_sret_off = loc;
        loc += 8;
        sret_gp = reserved_gp++;
    }
    if (cur_func_variadic) {
        loc = calc_align(loc, 8);
        cur_va_base_off = loc;
        scc_va_base_off = loc;
        loc += 8;
        va_gp = reserved_gp++;
    }

    for (ps = sym->next; ps != NULL && param_count < 64; ps = ps->next) {
        size = type_size(&ps->type, &align);
        if (align < 1)
            align = 1;
        p_is_struct[param_count] = is_aggregate_type(&ps->type);
        p_old_double[param_count] = (ps->old_style == 2 &&
                                     (ps->type.t & T_BTYPE) == T_FLOAT);
        p_size[param_count] = size;
        alloc_size = size;
        if (p_is_struct[param_count] && alloc_size < 8)
            alloc_size = 8;
        if ((ps->type.t & T_BTYPE) == T_LDOUBLE && alloc_size < 16)
            alloc_size = 16;
        loc = calc_align(loc, align);
        p_offset[param_count] = loc;
        loc += alloc_size;
        p_width[param_count] = p_is_struct[param_count] ? 8 : type_bytes(&ps->type);
        if (p_width[param_count] <= 0)
            p_width[param_count] = 1;
        if (((ps->type.t & T_BTYPE) == T_LDOUBLE))
            p_width[param_count] = 16;
        p_bt[param_count] = ps->type.t & T_BTYPE;
        if ((ps->v & ~SC_PARAMS) != 0)
            sym_push(ps->v & ~SC_PARAMS, &ps->type, SC_LOCAL | SC_LVAL, p_offset[param_count]);
        param_count++;
    }

    gp_used = reserved_gp;
    for (i = 0; i < param_count; i++) {
        p_kind[i] = 0;
        p_reg[i] = 0;
        p_stack_off[i] = 0;
        if (p_bt[i] == T_LDOUBLE) {
            p_kind[i] = 2;
            p_stack_off[i] = stack_bytes;
            stack_bytes += 16;
        } else if (is_float_bt(p_bt[i])) {
            if (sse_used < 8) {
                p_kind[i] = 1;
                p_reg[i] = sse_used++;
            } else {
                p_kind[i] = 2;
                p_stack_off[i] = stack_bytes;
                stack_bytes += 8;
            }
        } else {
            if (gp_used < 6) {
                p_kind[i] = 0;
                p_reg[i] = gp_used++;
            } else {
                p_kind[i] = 2;
                p_stack_off[i] = stack_bytes;
                stack_bytes += 8;
            }
        }
    }

    if (sret_gp >= 0)
        emit_store_mem(R_15, cur_sret_off, 8, arg_regs[sret_gp]);
    if (va_gp >= 0)
        emit_store_mem(R_15, cur_va_base_off, 8, arg_regs[va_gp]);

    for (i = 0; i < param_count; i++) {
        int width = p_width[i];
        if (width <= 0)
            width = 1;
        if (p_kind[i] == 0) {
            emit_store_mem(R_15, p_offset[i], width, arg_regs[p_reg[i]]);
        } else if (p_kind[i] == 1) {
            if (p_old_double[i]) {
                Type dbl, flt;
                dbl.t = T_DOUBLE; dbl.ref = NULL; dbl.align = 0;
                flt.t = T_FLOAT; flt.ref = NULL; flt.align = 0;
                emit_xmm_to_rax_bits(p_reg[i], 0);
                emit_convert_rax_bits(&dbl, &flt);
                emit_store_mem(R_15, p_offset[i], width, R_AX);
            } else {
                emit_xmm_to_rax_bits(p_reg[i], p_bt[i] == T_FLOAT);
                emit_store_mem(R_15, p_offset[i], width, R_AX);
            }
        } else {
            if (p_bt[i] == T_LDOUBLE) {
                emit_lea(R_8, R_BP, 16 + p_stack_off[i]);
                emit_lea(R_9, R_15, p_offset[i]);
                emit_copy_bytes(R_8, R_9, 16);
            } else if (p_old_double[i]) {
                Type dbl, flt;
                dbl.t = T_DOUBLE; dbl.ref = NULL; dbl.align = 0;
                flt.t = T_FLOAT; flt.ref = NULL; flt.align = 0;
                emit_load_mem(R_AX, R_BP, 16 + p_stack_off[i], 8);
                emit_convert_rax_bits(&dbl, &flt);
                emit_store_mem(R_15, p_offset[i], width, R_AX);
            } else {
                emit_load_mem(R_AX, R_BP, 16 + p_stack_off[i], 8);
                emit_store_mem(R_15, p_offset[i], width, R_AX);
            }
        }
    }

    for (i = 0; i < param_count; i++) {
        if (!p_is_struct[i])
            continue;
        emit_load_mem(R_8, R_15, p_offset[i], 8);
        emit_lea(R_9, R_15, p_offset[i]);
        emit_copy_bytes(R_8, R_9, p_size[i]);
    }
}

void gen_epilog(void)
{
    int frame = calc_align(loc + 8 * MAX_TEMP_SLOTS, 16) + 8;
    unsigned char *p;
    int i;

    /* Restore r15, then mov rsp, rbp; pop rbp; ret */
    emit_load_mem(R_15, R_BP, -8, 8);
    emit_byte(0x48);
    emit_byte(0x89);
    emit_byte(0xEC);
    emit_pop(R_BP);
    emit_byte(0xC3);

    ensure_text(func_begin_ind + MACHO_PROLOG_SIZE);
    p = (unsigned char *)(sec_text->data + func_begin_ind);
    p[0] = 0x55;             /* push rbp */
    p[1] = 0x48; p[2] = 0x89; p[3] = 0xE5; /* mov rbp, rsp */
    p[4] = 0x41; p[5] = 0x57; /* push r15 */
    p[6] = 0x48; p[7] = 0x81; p[8] = 0xEC; /* sub rsp, imm32 */
    p[9] = (unsigned char)(frame & 0xff);
    p[10] = (unsigned char)((frame >> 8) & 0xff);
    p[11] = (unsigned char)((frame >> 16) & 0xff);
    p[12] = (unsigned char)((frame >> 24) & 0xff);
    p[13] = 0x49; p[14] = 0x89; p[15] = 0xE7; /* mov r15, rsp */
    for (i = 16; i < MACHO_PROLOG_SIZE; i++)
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
        if (scc_init_bit_width > 0) {
            int j;
            unsigned long long bv = (unsigned long long)optop->value;
            for (j = 0; j < scc_init_bit_width; j++) {
                int ab = scc_init_bit_offset + j;
                unsigned char *bp = (unsigned char *)ptr + ab / 8;
                unsigned char bm = (unsigned char)(1U << (ab % 8));
                if ((bv >> j) & 1ULL)
                    *bp |= bm;
                else
                    *bp &= (unsigned char)~bm;
            }
            operand_pop();
            return;
        }
        if (bt == T_PTR) {
            if (optop->r & SC_SYM) {
                memset(ptr, 0, 8);
                coffreloc_add_addend(sec, optop->sym, c, SCC_RELOC_ABS64, optop->value);
            } else {
                *(long long *)ptr = (long long)optop->value;
            }
        } else if (bt == T_CHAR) {
            if (type->t & T_QBOOL) {
                int sbt = optop->type.t & T_BTYPE;
                long long cv = optop->value;
                if (sbt == T_FLOAT || sbt == T_DOUBLE || sbt == T_LDOUBLE) {
                    unsigned long long bits = (unsigned long long)cv;
                    if (sbt == T_FLOAT)
                        bits &= 0x7fffffffULL;
                    else
                        bits &= 0x7fffffffffffffffULL;
                    cv = bits != 0;
                } else {
                    cv = cv != 0;
                }
                *(char *)ptr = (char)cv;
            } else {
                *(char *)ptr = (char)optop->value;
            }
        } else if (bt == T_SHORT) {
            *(short *)ptr = (short)optop->value;
        } else if (bt == T_FLOAT) {
            int sbt = optop->type.t & T_BTYPE;
            if (sbt == T_FLOAT) {
                *(int *)ptr = (int)optop->value;
            } else if (sbt == T_DOUBLE) {
                double d;
                float f;
                memcpy(&d, &optop->value, sizeof(d));
                f = (float)d;
                memcpy(ptr, &f, sizeof(f));
            } else {
                long long iv = optop->value;
                float f;
                if (type_is_unsigned(&optop->type) && type_bytes(&optop->type) == 4)
                    iv = (unsigned int)iv;
                f = (float)iv;
                memcpy(ptr, &f, sizeof(f));
            }
        } else if (bt == T_DOUBLE) {
            int sbt = optop->type.t & T_BTYPE;
            if (sbt == T_DOUBLE) {
                *(long long *)ptr = (long long)optop->value;
            } else if (sbt == T_FLOAT) {
                unsigned int fb = (unsigned int)optop->value;
                float f;
                double d;
                memcpy(&f, &fb, sizeof(f));
                d = (double)f;
                memcpy(ptr, &d, sizeof(d));
            } else {
                long long iv = optop->value;
                double d;
                if (type_is_unsigned(&optop->type) && type_bytes(&optop->type) == 4)
                    iv = (unsigned int)iv;
                d = (double)iv;
                memcpy(ptr, &d, sizeof(d));
            }
        } else if (bt == T_LDOUBLE) {
            int sbt = optop->type.t & T_BTYPE;
            unsigned long long dbits = 0;
            unsigned char x87[16];
            if (sbt == T_DOUBLE || sbt == T_LDOUBLE) {
                dbits = (unsigned long long)optop->value;
            } else if (sbt == T_FLOAT) {
                unsigned int fb = (unsigned int)optop->value;
                float f;
                double d;
                memcpy(&f, &fb, sizeof(f));
                d = (double)f;
                memcpy(&dbits, &d, sizeof(d));
            } else {
                long long iv = optop->value;
                double d;
                if (type_is_unsigned(&optop->type) && type_bytes(&optop->type) == 4)
                    iv = (unsigned int)iv;
                d = (double)iv;
                memcpy(&dbits, &d, sizeof(d));
            }
            double_bits_to_x87(dbits, x87);
            memcpy(ptr, x87, 16);
        } else if (bt == T_LONG) {
            if (optop->r & SC_SYM) {
                memset(ptr, 0, 8);
                coffreloc_add_addend(sec, optop->sym, c, SCC_RELOC_ABS64, optop->value);
            } else {
                *(long long *)ptr = (long long)optop->value;
            }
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
                emit_lea(R_CX, R_15, c);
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
            if (scc_init_bit_width > 0) {
                optop->bit_width = scc_init_bit_width;
                optop->bit_offset = scc_init_bit_offset;
            }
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
    if ((type->t & T_BTYPE) == T_STRUCT && type->ref && type->ref->flex_extra > 0)
        size += type->ref->flex_extra;

    if (size < 0) {
        if ((type->t & T_ARRAY) && type->ref &&
            (type->ref->type.t & T_BTYPE) == T_CHAR) {
            type->ref->c = (int)strlen((char *)tkstr.data) + 1;
            size = type_size(type, &align);
        }
        if (size < 0 && (type->t & T_ARRAY) && type->ref && type->ref->c < 0) {
            /* File-scope tentative definition with incomplete array type
               reserves one element while preserving the declared type for typeof. */
            size = type_size(&type->ref->type, &align);
        }
        if (size < 0) {
            error("类型尺寸未知");
        }
    }

    if ((r & SC_VALMASK) == SC_LOCAL && scc_type_has_vla(type)) {
        /* VLA 对象：帧中保留固定可用区（运行时维度用于 sizeof/步长），
           同一函数内声明的 VLA 同时存在时各自拥有独立地址。 */
        size = 8192;
        align = 16;
    }
    if ((type->t & T_ARRAY) && size >= 16 && align < 16)
        align = 16;
    if ((r & SC_VALMASK) == SC_LOCAL) {
        loc = calc_align(loc, align);
        *addr = loc;
        loc += size;
    } else {
        if (has_init == 1)
            sec = sec_data;
        else if (has_init == 2)
            sec = sec_rdata;
        else
            sec = sec_bss;

        if (align > sec->align)
            sec->align = align;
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

void gen_builtin_va_start(void)
{
    operand_push(&char_pointer_type, SC_LOCAL | SC_LVAL, scc_va_base_off);
}

void gen_builtin_va_arg(Type *ty)
{
    Operand ap = *optop;
    int abt = ty->t & T_BTYPE;
    int isagg = is_aggregate_bt(abt) || abt == T_LDOUBLE;
    int align, size = 0, addr = 0;
    int slot = va_slot_size(ty);

    if (ap.r & SC_LVAL) {
        emit_get_addr_to_reg(&ap, R_11);
        emit_load_mem(R_10, R_11, 0, 8);
    } else {
        emit_get_value_to_reg(&ap, R_10);
    }

    if (isagg) {
        size = type_size(ty, &align);
        allocate_storage(ty, SC_LOCAL, 0, 0, &addr);
        emit_mov_rr(R_8, R_10);
        emit_lea(R_9, R_15, addr);
        emit_copy_bytes(R_8, R_9, size);
    } else {
        emit_load_mem_typed(R_8, R_10, 0, type_bytes(ty), type_is_unsigned(ty));
    }

    emit_add_imm(R_10, slot);
    if (ap.r & SC_LVAL)
        emit_store_mem(R_11, 0, 8, R_10);

    operand_pop();
    if (isagg) {
        operand_push(ty, SC_LOCAL | SC_LVAL, addr);
    } else {
        int newslot = alloc_temp_slot();
        emit_store_slot(newslot, R_8);
        operand_push(ty, SC_TEMP, 0);
        optop->slot = newslot;
    }
}
