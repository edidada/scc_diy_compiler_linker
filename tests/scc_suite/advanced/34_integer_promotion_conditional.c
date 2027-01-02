/* Integer promotions for bit-fields/small integers and ?: usual arithmetic conversions. */

int f_test(void)
{
    return 7;
}

int main(void)
{
    struct {
        unsigned u3:3;
        unsigned u31:31;
        unsigned u32:32;
        unsigned long ul31:31;
        unsigned long long ull31:31;
        unsigned long long ull33:33;
        unsigned long long ull64:64;
        unsigned char c;
    } s = { 1, 1, 1, 1, 1, 1, 1, 1 };

    if (!((s.u3 - 100) < 0)) return 1;
    if (!((s.u31 - 100) < 0)) return 2;
    if ((s.u32 - 100) < 0) return 3;
    if (!((s.ul31 - 100) < 0)) return 4;
    if (!((s.ull31 - 100) < 0)) return 5;
    if ((s.ull33 - 100) < 0) return 6;
    if ((s.ull64 - 100) < 0) return 7;
    if (!((s.c - 100) < 0)) return 8;

    if (!(((1 ? s.u3 : 1) - 100) < 0)) return 9;
    if (!(((1 ? s.u31 : 1) - 100) < 0)) return 10;
    if (((1 ? s.u32 : 1) - 100) < 0) return 11;
    if (!(((1 ? s.ul31 : 1) - 100) < 0)) return 12;
    if ((s.u32 << 1) < 2) return 13;
    if (!((s.u3 << 1) - 100 < 0)) return 14;
    if (!((-s.u3 - 100) < 0)) return 15;
    if (!((~s.u3 - 100) < 0)) return 16;
    if (!((+s.u3 - 100) < 0)) return 17;

    {
        unsigned char uc = 200;
        unsigned short us = 65535;
        if (!((uc - 300) < 0)) return 18;
        if (!((us - 70000) < 0)) return 19;
        if (!(((1 ? uc : 1) - 300) < 0)) return 20;
        if (((1 ? (unsigned)1 : 1) - 100) < 0) return 21;
    }
    {
        int (*fp)(void) = 1 ? f_test : (void *)0;
        if (fp != f_test) return 22;
        if (fp() != 7) return 23;
    }
    return 0;
}
