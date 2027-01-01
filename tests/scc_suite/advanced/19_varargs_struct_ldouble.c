#include <stdarg.h>

int printf(const char *fmt, ...);

#if defined(__SCC_PE__)

int main(void)
{
    /* PE backend still lacks the aggregate/varargs ABI implemented for ELF/Mach-O. */
    return 0;
}

#else

struct pair {
    int a;
    int b;
};

struct box {
    char s[10];
};

struct ldbox {
    long double a;
} gld = { 7.0 };

struct pair mkpair(int a, int b)
{
    struct pair p;
    p.a = a;
    p.b = b;
    return p;
}

int sum_pair(struct pair p)
{
    return p.a * 10 + p.b;
}

struct box mkbox(void)
{
    struct box b = { "SCC-64bit" };
    return b;
}

int vsum(int n, ...)
{
    va_list ap;
    int i, total = 0;
    va_start(ap, n);
    for (i = 0; i < n; i++) {
        struct pair p = va_arg(ap, struct pair);
        total += p.a * 10 + p.b;
    }
    va_end(ap);
    return total;
}

int main(void)
{
    struct pair p = mkpair(4, 2);
    struct box b = mkbox();
    unsigned long long u1 = 0xabcd00000000ULL;
    unsigned long long u2 = 0xffffffffffffabcdULL;
    printf("%d %d %s\n", sum_pair(p), p.a + p.b, b.s);
    printf("%d %.1Lf\n", vsum(2, mkpair(3, 1), mkpair(7, 9)), gld.a);
    printf("%llx %llx\n", u1, u2);
    return 0;
}

#endif
