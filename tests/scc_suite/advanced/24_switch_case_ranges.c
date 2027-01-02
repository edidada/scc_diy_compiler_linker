/* M8 regression: GNU switch case ranges, 64-bit case constants and
 * case-constant constant expressions (including LLONG_MIN via subtraction). */
static int range_s32(int x)
{
    switch (x)
    {
    case -10 ... -1:
        return 1;
    case 0:
        return 2;
    case 1 ... 5:
        return 3;
    case 10 ... 20:
        return 4;
    default:
        return 5;
    }
}

#if !defined(__SCC_PE__)
static int range_s64(long long x)
{
    switch (x)
    {
    case -9223372036854775807LL - 1LL ... -1000000000000LL:
        return 1;
    case 1LL ... 99LL:
        return 2;
    case 1000000000000LL ... 9223372036854775807LL:
        return 3;
    default:
        return 4;
    }
}

static int range_u64(unsigned long long x)
{
    switch (x)
    {
    case 0ULL:
        return 1;
    case 1ULL ... 9ULL:
        return 2;
    case 10000000000000000000ULL ... 18446744073709551615ULL:
        return 3;
    default:
        return 4;
    }
}
#endif

int main(void)
{
#if defined(__SCC_PE__)
    /* PE regression is compile/link-only; still exercise range codegen. */
    return range_s32(0) == 2 ? 0 : 1;
#else
    if (range_s32(-10) != 1)
        return 1;
    if (range_s32(-1) != 1)
        return 2;
    if (range_s32(0) != 2)
        return 3;
    if (range_s32(1) != 3)
        return 4;
    if (range_s32(5) != 3)
        return 5;
    if (range_s32(6) != 5)
        return 6;
    if (range_s32(10) != 4)
        return 7;
    if (range_s32(20) != 4)
        return 8;

    if (range_s64(-9223372036854775807LL - 1LL) != 1)
        return 9;
    if (range_s64(-1000000000000LL) != 1)
        return 10;
    if (range_s64(-999999999999LL) != 4)
        return 11;
    if (range_s64(1LL) != 2)
        return 12;
    if (range_s64(99LL) != 2)
        return 13;
    if (range_s64(100LL) != 4)
        return 14;
    if (range_s64(1000000000000LL) != 3)
        return 15;
    if (range_s64(9223372036854775807LL) != 3)
        return 16;

    if (range_u64(0ULL) != 1)
        return 17;
    if (range_u64(1ULL) != 2)
        return 18;
    if (range_u64(9ULL) != 2)
        return 19;
    if (range_u64(10ULL) != 4)
        return 20;
    if (range_u64(9999999999999999999ULL) != 4)
        return 21;
    if (range_u64(10000000000000000000ULL) != 3)
        return 22;
    if (range_u64(18446744073709551615ULL) != 3)
        return 23;
    return 0;
#endif
}
