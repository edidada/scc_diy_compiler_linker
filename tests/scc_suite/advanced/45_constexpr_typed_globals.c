/* Typed constant-expression regression: enum and array-bound casts,
 * pointer-scaled constant arithmetic, unsigned comparisons, comma inside
 * parentheses, and floating constant folding for global/static initializers. */

enum {
    E_SUM = 1 + 2 * 3,
    E_CHAR = (char)0xffffff0f,
    E_SHORT = (short)0xffff010f,
    E_UCHAR = (unsigned char)0xffffffff,
    E_USHORT = (unsigned short)0xffff800f,
    E_UINT_SHIFT = (unsigned int)0xfffffffffff >> 31,
    E_ULONG_DIV = (unsigned long)-1 / ((long)1 << 62) + 1,
    E_UCMP = (unsigned)1 < -1,
    E_ULE = (unsigned)1 <= -1,
    E_PTR_ADD = (int *)0 + 2,
    E_PTR_SUB = (int *)16 - 1,
    E_PTR_DIFF = (int *)16 - (int *)4,
    E_COMMA = (1, 3)
};

double gd = 0.0 ? 55 : (0, 1 + 1 * 5.0 / 2 * (double)2 * (int)2.0);
float gf = 3.5f * 2.0f - 1.0f;
int gcmp = -1.0 < 0.0;

static int check_arrays(void)
{
    char a[(char)0xffffff0f];
    short b[(short)0xffff010f];
    char c[(unsigned char)0xffffffff];
    char d[(unsigned int)0xfffffffffff >> 31];
    char e[(unsigned long)-1 / ((long)1 << 62) + 1];
    char f[(int *)16 - (int *)4];
    char g[(1, 3)];
    char h[E_SUM];
    return sizeof(a) == 15 && sizeof(b) == 542 && sizeof(c) == 255 &&
           sizeof(d) == 1 && sizeof(e) == 4 && sizeof(f) == 3 &&
           sizeof(g) == 3 && sizeof(h) == 7;
}

int main(void)
{
    static int se1 = -1.0 == 0.0;
    static int se2 = -1.0 != 0.0;
    static int se3 = -1.0 < 0.0;
    if (E_SUM != 7 || E_CHAR != 15 || E_SHORT != 271 || E_UCHAR != 255)
        return 1;
    if (E_USHORT != 0x800f || E_UINT_SHIFT != 1 || E_ULONG_DIV != 4)
        return 2;
    if (E_UCMP != 1 || E_ULE != 1 || E_PTR_ADD != 8 || E_PTR_SUB != 12 ||
        E_PTR_DIFF != 3 || E_COMMA != 3)
        return 3;
    if (!check_arrays())
        return 4;
    if (gcmp != 1 || se1 != 0 || se2 != 1 || se3 != 1)
        return 5;
    if (!(gd > 10.999 && gd < 11.001))
        return 6;
    if (!(gf > 5.999f && gf < 6.001f))
        return 7;
    return 0;
}
