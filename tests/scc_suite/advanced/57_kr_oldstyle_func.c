/* M7 declaration regression: K&R old-style function definitions,
 * default argument promotion for float parameters, explicit float
 * prototype compatibility, and block-scope function declaration whose
 * definition follows the caller. */
#ifdef __SCC_PE__
int main(void)
{
    return 0;
}
#else
int printf(const char *fmt, ...);

float fx(x)
float x;
{
    return 2.0f * x;
}

void func(float a);

void func(a)
float a;
{
    printf("%g\n", a);
}

int main(void)
{
    float fy();
    float a = fx(2.0);
    float b = fy(10.0f);

    if (!(a > 3.99f && a < 4.01f))
        return 1;
    if (!(b > 29.99f && b < 30.01f))
        return 2;
    printf("%g %g\n", a, b);
    func(1);
    return 0;
}

float fy(x)
float x;
{
    return 3.0f * x;
}
#endif
