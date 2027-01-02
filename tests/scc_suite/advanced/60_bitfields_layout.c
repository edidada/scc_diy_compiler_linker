/* M7 regression: GCC-compatible bit-field layout, packed bit-fields,
   #pragma pack(1)/pop, enum bit-field signedness, read/write/init/inc. */
#include <stddef.h>

enum bf_enum { BF_ZERO = 0, BF_148 = 148, BF_149 = 149 };

struct plain_bits {
    short a;
    char b;
    int c : 2;
    int d : 3;
    int e : 3;
};

struct wide_bits {
    unsigned x : 12;
    unsigned char y : 7;
    unsigned z : 28;
    unsigned a : 4;
    unsigned b : 5;
};

struct __attribute__((packed)) packed_bits {
    unsigned x : 12;
    unsigned char y : 7;
    unsigned z : 28;
    unsigned a : 4;
    unsigned b : 5;
};

#pragma pack(push, 1)
struct pragma_bits {
    unsigned x : 12;
    unsigned char y : 7;
    unsigned z : 28;
    unsigned a : 4;
    unsigned b : 5;
};
#pragma pack(pop)

struct after_pop {
    int x;
    char y;
};

struct enum_bits {
    enum bf_enum code : 8;
    unsigned flag : 1;
};

struct zero_width {
    unsigned a : 3;
    int : 0;
    unsigned b : 5;
};

struct trailing_zero {
    int a : 3;
    int : 0;
};

struct __attribute__((packed)) wide_packed {
    int x : 12;
    char y : 6;
    long long z : 63;
    char a : 4;
    long long b : 2;
};

static int test_plain(void)
{
    struct plain_bits s = { 1, 2, 3, 4, 5 };
    if (sizeof(struct plain_bits) != 4)
        return 1;
    if (s.a != 1 || s.b != 2 || s.c != -1 || s.d != -4 || s.e != -3)
        return 2;
    s.c = 1;
    s.d = 3;
    s.e = 2;
    if (s.c != 1 || s.d != 3 || s.e != 2)
        return 3;
    return 0;
}

static int check_wide(struct wide_bits *s, struct wide_bits *init)
{
    if (s->x != 0xabc || s->y != 0x55 || s->z != 0x1234567)
        return 1;
    if (s->a != 0xf || s->b != 0x15)
        return 2;
    if (init->x != 1 || init->y != 2 || init->z != 3 ||
        init->a != 4 || init->b != 5)
        return 3;
    return 0;
}

static int test_packed(void)
{
    struct __attribute__((packed)) packed_bits p;
    struct wide_bits w;
    struct pragma_bits q;
    struct after_pop ap;
    struct wide_packed wp;
    if (sizeof(struct wide_bits) != 12)
        return 10;
    if (sizeof(struct __attribute__((packed)) packed_bits) != 7)
        return 11;
    if (_Alignof(struct __attribute__((packed)) packed_bits) != 1)
        return 12;
    if (sizeof(struct pragma_bits) != 7)
        return 13;
    if (_Alignof(struct pragma_bits) != 1)
        return 14;
    if (sizeof(struct after_pop) != 8)
        return 15;
    if (sizeof(struct wide_packed) != 11)
        return 16;

    w = (struct wide_bits){ 1, 2, 3, 4, 5 };
    p = (struct __attribute__((packed)) packed_bits){ 1, 2, 3, 4, 5 };
    q = (struct pragma_bits){ 1, 2, 3, 4, 5 };
    if (w.x != 1 || w.y != 2 || w.z != 3 || w.a != 4 || w.b != 5)
        return 20;
    if (p.x != 1 || p.y != 2 || p.z != 3 || p.a != 4 || p.b != 5)
        return 21;
    if (q.x != 1 || q.y != 2 || q.z != 3 || q.a != 4 || q.b != 5)
        return 22;
    p.x = 0xabc;
    p.y = 0x55;
    p.z = 0x1234567;
    p.a = 0xf;
    p.b = 0x15;
    if (p.x != 0xabc || p.y != 0x55 || p.z != 0x1234567 ||
        p.a != 0xf || p.b != 0x15)
        return 24;
    wp.x = 3;
    wp.y = 30;
    wp.z = 0x123456789abcdef0LL;
    wp.a = 5;
    wp.b = 2;
    if (wp.x != 3 || wp.y != 30 || wp.z != 0x123456789abcdef0LL ||
        wp.a != 5 || wp.b != -2)
        return 25;
    return 0;
}

static int test_enum_and_zero(void)
{
    struct enum_bits u;
    struct zero_width zw;
    unsigned side = 1;

    if (sizeof(struct enum_bits) != 4)
        return 30;
    u.code = BF_148;
    u.flag = 1;
    if ((int)u.code != 148 || u.flag != 1)
        return 31;
    u.code = BF_149;
    if ((int)u.code != 149)
        return 32;
    if (sizeof(struct zero_width) != 8)
        return 33;
    if (sizeof(struct trailing_zero) != 4)
        return 34;
    zw.a = 5;
    zw.b = 17;
    if (zw.a != 5 || zw.b != 17)
        return 35;
    if (side - 1u >= 1u)
        return 36;
    return 0;
}

int main(void)
{
    int r;
    r = test_plain();
    if (r)
        return r;
    r = test_packed();
    if (r)
        return r;
    r = test_enum_and_zero();
    if (r)
        return r;
    return 0;
}
