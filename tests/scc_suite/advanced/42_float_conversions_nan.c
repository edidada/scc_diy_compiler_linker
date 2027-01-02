/* Floating point conversions and NaN comparison semantics. */
int main(void)
{
    unsigned long u;
    double d;
    double z;
    double n;
    float f;
    float fz;
    float fn;

    u = (unsigned long)(long)-1;
    d = (double)u;
    if (d != 18446744073709551616.0)
        return 1;
    f = (float)u;
    if (f != 18446744073709551616.0f)
        return 2;

    u = 9223372036854775808UL;
    d = (double)u;
    if (d != 9223372036854775808.0)
        return 3;
    f = (float)u;
    if (f != 9223372036854775808.0f)
        return 4;

    z = 0.0;
    n = z / z;
    if (n == n)
        return 5;
    if (!(n != n))
        return 6;
    if (n < 0.0 || n <= 0.0 || n > 0.0 || n >= 0.0)
        return 7;
    if (!n)
        return 8;
    if (n ? 0 : 1)
        return 9;

    fz = 0.0f;
    fn = fz / fz;
    if (fn == fn || !(fn != fn))
        return 10;
    if (fn < 0.0f || fn <= 0.0f || fn > 0.0f || fn >= 0.0f)
        return 11;

    if (!(1.5 < 2.0) || !(2.0 <= 2.0) || !(3.0 > 2.5) || !(2.5 >= 2.5))
        return 12;
    if (1.5 == 2.0 || 2.0 != 2.0)
        return 13;
    return 0;
}
