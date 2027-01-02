int printf(const char *fmt, ...);

int sum_down(int n)
{
    int acc = 0;
    if (n <= 0)
        return 0;
    acc = n + sum_down(n - 1);
    return acc;
}

int mix_args(int a, int b, int c, int d, int e, int f, int g)
{
    int total = a + b + c + d + e + f + g;
    return total;
}

int main(void)
{
    int x = 3;
    int y = 5;
    int *px = &x;
    int *py = &y;

#if defined(__SCC_ELF__) || defined(__SCC_MACHO__)
    /* x86_64 locals grow upward in declaration order so calls and pointer
       arithmetic keep stable frame-relative addresses. */
    if ((char *)py - (char *)px != 4)
        return 1;
#endif

    *px = *px + 4;
    *py = *py - 2;
    if (x != 7 || y != 3)
        return 2;
    if (sum_down(5) != 15)
        return 3;
    if (mix_args(1, 2, 3, 4, 5, 6, 7) != 28)
        return 4;

    printf("%d %d %d %d\n", x, y, sum_down(4), mix_args(1, 2, 3, 4, 5, 6, 7));
    return 0;
}
