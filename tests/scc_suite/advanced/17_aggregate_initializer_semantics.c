/*
 * M7/M8 aggregate initializer regression:
 * - optional braces around scalar initializers and empty struct compound literals
 * - global/local compound literal copies (including nested struct members)
 * - anonymous struct/union group initialization and designators
 * - unbraced nested array/struct initializers, string member initialization
 * - chained member designators, GNU range designators, zero-filled omissions
 * - flexible array members do not change sizeof
 * - macro stringification keeps member access compact ("guv.b")
 *
 * The legacy PE backend does not implement these aggregate operations; keep
 * its compile/link-only smoke check green while validating values on ELF/Mach-O.
 */
#if defined(__SCC_PE__)

int main(void)
{
    return 0;
}

#else

typedef unsigned char u8;
typedef struct {} empty_s;

struct S { u8 a, b; u8 c[2]; };
struct T { u8 s[16]; u8 a; };
struct U { u8 a; struct S s; u8 b; struct T t; };
struct V { struct S s; struct T t; u8 a; };
struct W { struct V t; struct S s[]; };
struct contains_empty { u8 a; empty_s empty; u8 b; };

struct contains_empty ce = { { (1) }, (empty_s){}, 022 };
struct S gs = ((struct S){1, 2, 3, 4});
struct V gv2 = {(struct S){7, 8, {9, 10}}, {"hihi", 47}, 48};

union UV {
    struct { u8 a, b; };
    struct S s;
};
union UV guv = {{6, 5}};
union UV guv2 = {{.b = 7, .a = 8}};
union UV guv3 = {.b = 8, .a = 7};

struct SEA { int i, j, k, l; };
struct SEB { struct SEA a; int r[1]; };

#define SCC_STR(x) #x

static int bytes_eq(const u8 *p, const u8 *q, int n)
{
    int i;
    for (i = 0; i < n; i = i + 1)
        if (p[i] != q[i])
            return 0;
    return 1;
}

int main(void)
{
    static const u8 ce_exp[2] = { 1, 0x12 };
    static const u8 gs_exp[4] = { 1, 2, 3, 4 };
    static const u8 gv2_exp[22] = {
        7, 8, 9, 0x0a, 'h', 'i', 'h', 'i', 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0x2f, 0x30
    };
    static const u8 guv_exp[4] = { 6, 5, 0, 0 };
    static const u8 guv2_exp[4] = { 8, 7, 0, 0 };
    static const u8 guv3_exp[4] = { 7, 8, 0, 0 };
    static const u8 lv3_exp[22] = {
        7, 8, 9, 0x0a, 'h', 'o', 'h', 'o', 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0x31, 0x32
    };
    static const u8 lu_exp[23] = {
        3, 5, 6, 7, 8, 4, 'h', 'u', 'h', 'u', 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0x2b
    };
    static const u8 lu4_exp[23] = {
        3, 5, 6, 7, 0, 5, 'b', 'l', 'a', 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0x2c
    };
    static const u8 lt2_exp[17] = {
        0, 9, 9, 9, 0x43, 0x43, 0x43, 0x43, 0x42, 0x42, 0x42,
        0, 0, 0, 0, 0, 1
    };
    struct U lu = {3, 5, 6, 7, 8, 4, "huhu", 43};
    struct U lu4 = {3, {5, 6, 7}, 5, {"bla", {44}}};
    struct SEB b = { .a.j = 5 };
    struct T lt2 = { { [1 ... 5] = 9, [6 ... 10] = 0x42, [4 ... 7] = 0x43 }, 1 };
    struct V lv3 = {((struct S){7, 8, {9, 10}}), {"hoho", 49}, 50};
    const char *s = SCC_STR(guv.b);

    if (sizeof(struct W) != sizeof(struct V))
        return 1;
    if (!bytes_eq((const u8 *)&ce, ce_exp, 2))
        return 2;
    if (!bytes_eq((const u8 *)&gs, gs_exp, 4))
        return 3;
    if (!bytes_eq((const u8 *)&gv2, gv2_exp, 22))
        return 4;
    if (!bytes_eq((const u8 *)&guv, guv_exp, 4))
        return 5;
    if (!bytes_eq((const u8 *)&guv2, guv2_exp, 4))
        return 6;
    if (!bytes_eq((const u8 *)&guv3, guv3_exp, 4))
        return 7;
    if (!bytes_eq((const u8 *)&lu, lu_exp, 23))
        return 8;
    if (!bytes_eq((const u8 *)&lu4, lu4_exp, 23))
        return 9;
    if (!bytes_eq((const u8 *)&lt2, lt2_exp, 17))
        return 10;
    if (b.a.i != 0 || b.a.j != 5 || b.a.k != 0 || b.a.l != 0 || b.r[0] != 0)
        return 11;
    if (!bytes_eq((const u8 *)&lv3, lv3_exp, 22))
        return 12;
    if (lv3.a != 50)
        return 13;
    if (s[0] != 'g' || s[1] != 'u' || s[2] != 'v' || s[3] != '.' ||
        s[4] != 'b' || s[5] != 0)
        return 14;
    return 0;
}

#endif
