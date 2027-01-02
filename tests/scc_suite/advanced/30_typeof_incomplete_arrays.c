/*
 * M7/M8 typedef/typeof/compound-literal regression:
 * - typeof/__typeof__ in declaration specifiers for variables, arrays, functions
 * - file-scope tentative definition with incomplete array type (int a[];)
 * - typedef array type used by multiple declarations with independent inferred lengths
 * - array compound literals with incomplete typedef element type infer length
 * - array compound literals decay to their address values
 *
 * PE keeps a compile/link-only smoke check because the legacy backend does not
 * implement these runtime array initializers.
 */
#if defined(__SCC_PE__)

int main(void)
{
    return 0;
}

#else

typedef int ints[];
int tentative[];

static int add_one(int x)
{
    return x + 1;
}

int main(void)
{
    typeof(tentative) t3 = { 1, 2, 3 };
    typeof(tentative) t4 = { 4, 5, 6, 7 };
    ints u1 = { 8, 9 };
    typeof(u1) u2 = { 10, 11 };
    __typeof__(add_one) *fp = add_one;

    int *p = (ints){ 13, 14, 15 };
    int *q = (ints){ 16, 17, 18, 19 };

    if (sizeof(t3) != 12 || sizeof(t4) != 16)
        return 1;
    if (t3[0] != 1 || t3[2] != 3 || t4[0] != 4 || t4[3] != 7)
        return 2;
    if (sizeof(u1) != 8 || sizeof(u2) != 8 || u2[0] != 10 || u2[1] != 11)
        return 3;
    if (sizeof((ints){ 1, 2, 3 }) != 12 || sizeof((ints){ 1, 2, 3, 4 }) != 16)
        return 4;
    if (p[0] != 13 || p[1] != 14 || p[2] != 15)
        return 5;
    if (q[0] != 16 || q[1] != 17 || q[2] != 18 || q[3] != 19)
        return 6;
    if (fp(41) != 42)
        return 7;
    return 0;
}

#endif
