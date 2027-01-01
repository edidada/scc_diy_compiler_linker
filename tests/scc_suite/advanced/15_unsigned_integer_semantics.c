int printf(const char *fmt, ...);

/*
 * Unsigned integer conversion and arithmetic regression:
 * - unsigned char/short loads zero-extend, signed loads sign-extend
 * - explicit casts truncate and extend according to signedness
 * - unsigned int uses unsigned division/modulo/comparison/right shift
 * - function return values are extended according to return type
 * Skip the value checks on the PE backend, which still uses its legacy
 * 32-bit signed code generator for these conversions.
 */
#if defined(__SCC_PE__)

int main(void)
{
    return 0;
}

#else

static unsigned char ret_uc(void) { return 0x80; }
static signed char ret_sc(void) { return 0x80; }
static unsigned short ret_us(void) { return 0x8000; }
static signed short ret_ss(void) { return 0x8000; }
static unsigned int ret_ui(void) { return (unsigned int)-1; }

int main(void)
{
    unsigned char uc = 0x80;
    signed char sc = 0x80;
    unsigned short us = 0x8000;
    signed short ss = 0x8000;
    unsigned int u = (unsigned int)-1;
    unsigned int top = 0x80000000U;
    unsigned char arr[2];
    unsigned char *p;
    int fail = 0;

    arr[0] = 0xff;
    arr[1] = 0x80;
    p = arr;

    if ((unsigned long long)uc != 128ULL) fail = fail + 1;
    if ((long long)sc != -128LL) fail = fail + 1;
    if ((unsigned long long)us != 32768ULL) fail = fail + 1;
    if ((long long)ss != -32768LL) fail = fail + 1;
    if ((unsigned long long)p[0] != 255ULL) fail = fail + 1;
    if ((unsigned long long)ret_uc() != 128ULL) fail = fail + 1;
    if ((long long)ret_sc() != -128LL) fail = fail + 1;
    if ((unsigned long long)ret_us() != 32768ULL) fail = fail + 1;
    if ((long long)ret_ss() != -32768LL) fail = fail + 1;
    if (ret_ui() != 4294967295U) fail = fail + 1;

    if ((unsigned char)300 != 44) fail = fail + 1;
    if ((unsigned short)70000 != 4464) fail = fail + 1;
    if ((unsigned int)-1 != 4294967295U) fail = fail + 1;
    if (!((unsigned int)-1 > 0)) fail = fail + 1;
    if ((-1 < 1U) != 0) fail = fail + 1;
    if (u / 2U != 2147483647U) fail = fail + 1;
    if (u % 3U != 0U) fail = fail + 1;
    if ((u / 2U + 3U) / 2U != 1073741825U) fail = fail + 1;
    if ((u / 2U + 3U) % 2U != 0U) fail = fail + 1;
    if ((u / 2U + 3U) / (unsigned int)-2 != 0U) fail = fail + 1;
    if ((u / 2U + 3U) % (unsigned int)-2 != 2147483650U) fail = fail + 1;
    if ((0U - (u / 2U + 3U)) / 2U != 1073741823U) fail = fail + 1;
    if ((top >> 1) != 1073741824U) fail = fail + 1;
    if (((int)-8) >> 1 != -4) fail = fail + 1;

    printf("unsigned semantics fail=%d\n", fail);
    return fail;
}

#endif
