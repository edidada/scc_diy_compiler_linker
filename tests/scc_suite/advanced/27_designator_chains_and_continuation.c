/*
 * M7/M8 aggregate designator regression:
 * - mixed designator chains ([i].member[j].member and [i][j][k])
 * - continuation after a designated scalar initializes the next leaf subobject
 * - later designators reset the cursor relative to the enclosing brace level
 * - incomplete top-level arrays infer length from the highest designated slot
 * - parenthesized scalar casts at element boundaries are not compound literals
 *
 * PE keeps a compile/link-only smoke check because the legacy backend does not
 * implement aggregate initialization runtime copies.
 */
#if defined(__SCC_PE__)

int main(void)
{
    return 0;
}

#else

struct S { struct { int a, b; } x[3]; };

struct S g[] = { [1].x[0].b = 5, 6, 7 };
struct S h[] = { [0].x[2].b = 10, 11 };
struct S k[] = { [1].x[0].b = 5, 6, [0].x[1].a = 1, 2, 3 };
struct S v[] = { [0].x[0].a = 1, [0].x[1].b = 2, [0].x[0].a = 0 };

typedef struct { long a[2]; long b; } Row;
Row rows[] = { ((long)1), ((long)2), ((long)3), ((long)4), ((long)5), ((long)6) };

int main(void)
{
    struct S y[] = { [1].x[0].b = 5, 6, 7 };
    struct S z[] = { [0].x[2].b = 10, 11 };
    struct S w[] = { [1].x[0].b = 5, 6, [0].x[1].a = 1, 2, 3 };
    struct S u[] = { [0].x[0].a = 1, [0].x[1].b = 2, [0].x[0].a = 0 };
    int m[2][2][2] = { [1][0][1] = 1, 2, 3 };
    struct { int a; struct { int b, c; } s; int d; } t = { .s.c = 4, 5 };
    struct { int a; struct { int b, c; } s; int d; } t2 = { .s.b = 3, 4, 5 };

    if (sizeof(g) / sizeof(g[0]) != 2)
        return 1;
    if (g[1].x[0].a != 0 || g[1].x[0].b != 5 ||
        g[1].x[1].a != 6 || g[1].x[1].b != 7)
        return 2;
    if (sizeof(h) / sizeof(h[0]) != 2)
        return 3;
    if (h[0].x[2].a != 0 || h[0].x[2].b != 10 ||
        h[1].x[0].a != 11 || h[1].x[0].b != 0)
        return 4;
    if (sizeof(k) / sizeof(k[0]) != 2)
        return 5;
    if (k[0].x[1].a != 1 || k[0].x[1].b != 2 || k[0].x[2].a != 3 ||
        k[1].x[0].b != 5 || k[1].x[1].a != 6)
        return 6;
    if (sizeof(v) / sizeof(v[0]) != 1 || v[0].x[0].a != 0 ||
        v[0].x[1].a != 0 || v[0].x[1].b != 2)
        return 7;

    if (sizeof(y) / sizeof(y[0]) != 2 ||
        y[1].x[0].b != 5 || y[1].x[1].a != 6 || y[1].x[1].b != 7)
        return 8;
    if (sizeof(z) / sizeof(z[0]) != 2 ||
        z[0].x[2].b != 10 || z[1].x[0].a != 11)
        return 9;
    if (sizeof(w) / sizeof(w[0]) != 2 ||
        w[0].x[1].a != 1 || w[0].x[1].b != 2 || w[0].x[2].a != 3 ||
        w[1].x[0].b != 5 || w[1].x[1].a != 6)
        return 10;
    if (sizeof(u) / sizeof(u[0]) != 1 || u[0].x[0].a != 0 ||
        u[0].x[1].b != 2)
        return 11;

    if (m[1][0][1] != 1 || m[1][1][0] != 2 || m[1][1][1] != 3 ||
        m[0][0][0] != 0)
        return 12;
    if (t.a != 0 || t.s.b != 0 || t.s.c != 4 || t.d != 5)
        return 13;
    if (t2.a != 0 || t2.s.b != 3 || t2.s.c != 4 || t2.d != 5)
        return 14;

    if (sizeof(rows) / sizeof(rows[0]) != 2)
        return 15;
    if (rows[0].a[0] != 1 || rows[0].a[1] != 2 || rows[0].b != 3 ||
        rows[1].a[0] != 4 || rows[1].a[1] != 5 || rows[1].b != 6)
        return 16;
    return 0;
}

#endif
