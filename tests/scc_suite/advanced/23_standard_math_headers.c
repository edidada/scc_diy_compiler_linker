/* M6 standard-header regression: math.h must provide the C99 double-returning
 * declarations (sinh/cosh/tanh/round/trunc/...), so calls are not treated as
 * implicit-int calls and floating results are returned through xmm0. */
#include <math.h>
#include <stddef.h>

int main(void)
{
#if defined(__SCC_PE__)
    /* The PE regression is compile/link-only; keep it free of math-library
     * relocations that the bundled msvcrt import library does not provide. */
    return 0;
#else
    double (*unary[])(double) = { sinh, cosh, tanh, round, trunc, rint, log2, exp2, cbrt };
    double (*binary[])(double, double) = { hypot, fmax, fmin, fdim, nextafter };

    if (sizeof(unary) != 9 * sizeof(double (*)(double)))
        return 4;
    if (sizeof(binary) != 5 * sizeof(double (*)(double, double)))
        return 5;
    if (sizeof(sinh(0.5)) != sizeof(double))
        return 6;
    if ((int)(round(12.6) * 10.0) != 130)
        return 7;
    if ((int)(sinh(0.12) * 1000.0) != 120)
        return 8;
    if ((int)(cosh(0.12) * 1000.0) != 1007)
        return 9;
    if ((int)(tanh(0.12) * 1000.0) != 119)
        return 10;
    if ((int)(trunc(-2.9)) != -2)
        return 11;
    return 0;
#endif
}
