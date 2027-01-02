int printf(const char *fmt, ...);

#ifdef __SCC_PE__
int main(void)
{
    printf("ok\n");
    return 0;
}
#else

static int fails;
static void check(const char *name, int ok)
{
    if (!ok) {
        printf("fail %s\n", name);
        fails++;
    }
}

static int to_int(long double x)
{
    return (int)x;
}

int main(void)
{
    long double a = 12.34L;
    long double b = 56.78L;
    long double c = 0.0L;
    long double t;
    double d;
    float f;

    check("add", (int)(a + b) == 69);
    check("sub", (int)(a - b) == -44);
    check("mul", (int)(a * b) == 700);
    check("div", (a / b > 0.217L && a / b < 0.218L));
    check("unary", (int)(-a) == -12);

    check("eq", (a == a) && !(a == b));
    check("neq", (a != b) && !(a != a));
    check("lt", (a < b) && !(b < a));
    check("leq", (a <= a) && (a <= b) && !(b <= a));
    check("gt", (b > a) && !(a > b));
    check("geq", (a >= a) && (b >= a) && !(a >= b));

    check("cond_true", (a ? 1 : 0) == 1);
    t = a * c;
    check("cond_zero", (t ? 0 : 1) == 1);

    check("cast_int", (int)a == 12 && to_int(b) == 56);
    check("cast_from_int", (int)(long double)42 == 42);
    d = (double)(a + b);
    check("cast_double", (int)d == 69);
    f = (float)(a + b);
    check("cast_float", (int)f == 69);
    check("cast_to_ld", (int)(long double)d == 69);
    t = 7;
    check("assign_int_to_ld", (int)t == 7);

    t = a;
    t += b;
    check("compound", (int)t == 69);
    t *= 2;
    check("compound_mul", (int)t == 138);

    if (fails)
        return 1;
    printf("ok\n");
    return 0;
}
#endif
