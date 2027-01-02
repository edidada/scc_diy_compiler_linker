/* M6 preprocessor regression: #if evaluates integer constants with
   intmax_t/uintmax_t semantics (usual arithmetic conversions, logical vs
   arithmetic shifts, unsigned wrap, ternary result type and suffixes). */

#if 18446744073709551615ULL > 0
#define IMPL_U64 1
#else
#define IMPL_U64 0
#endif

#if -1 > 0U
#define IMPL_COMPARE 1
#else
#define IMPL_COMPARE 0
#endif

#if -1 < 0U
#define IMPL_COMPARE_LT 1
#else
#define IMPL_COMPARE_LT 0
#endif

#if (1U - 2U) > 0
#define IMPL_WRAP 1
#else
#define IMPL_WRAP 0
#endif

#if (0x8000000000000000ULL >> 63) == 1
#define IMPL_LSHIFT 1
#else
#define IMPL_LSHIFT 0
#endif

#if (1 ? -1 : 0U) > 0
#define IMPL_TERNARY 1
#else
#define IMPL_TERNARY 0
#endif

#if (~0U == 18446744073709551615ULL) && (-1U > 0)
#define IMPL_BITNOT 1
#else
#define IMPL_BITNOT 0
#endif

#if (10U / 3U == 3) && (10U % 3U == 1) && (-10 / 3 == -3) && (-10 % 3 == -1)
#define IMPL_DIV 1
#else
#define IMPL_DIV 0
#endif

#if 0x8000000000000000 > 0
#define IMPL_UNSUFFIXED_HEX 1
#else
#define IMPL_UNSUFFIXED_HEX 0
#endif

#if (0 ? (1 / 0) : 7) == 7 && (1 || (1 / 0)) && !(0 && (1 / 0))
#define IMPL_SHORT_CIRCUIT 1
#else
#define IMPL_SHORT_CIRCUIT 0
#endif

#if (0xFFFFFFFFFFFFFFFFULL + 1ULL) == 0 && (3ULL << 63) == 0x8000000000000000ULL
#define IMPL_OVERFLOW 1
#else
#define IMPL_OVERFLOW 0
#endif

int main(void)
{
    if (!IMPL_U64)
        return 1;
    if (!IMPL_COMPARE)
        return 2;
    if (IMPL_COMPARE_LT)
        return 11;
    if (!IMPL_WRAP)
        return 3;
    if (!IMPL_LSHIFT)
        return 4;
    if (!IMPL_TERNARY)
        return 5;
    if (!IMPL_BITNOT)
        return 6;
    if (!IMPL_DIV)
        return 7;
    if (!IMPL_UNSUFFIXED_HEX)
        return 8;
    if (!IMPL_SHORT_CIRCUIT)
        return 9;
    if (!IMPL_OVERFLOW)
        return 10;
    return 0;
}
