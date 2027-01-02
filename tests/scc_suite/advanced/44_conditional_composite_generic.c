/* M8 type-system regression: conditional operator composite pointer types,
 * array/function decay, cast qualifier stripping, _Generic unevaluated
 * controlling expressions and bit-field width constant expressions. */
struct pair {
    int a;
    int b;
};

static int called;
static int (*ar)[];

static void target(void)
{
    called = called + 1;
}

static int member_sum(struct pair *p, int which)
{
    int v1 = (which != 0 ? p : (void *)0)->a;
    int v2 = (which == 0 ? (void *)0 : p)->b;
    return v1 + v2;
}

typedef int vec4[4];

static int array_param_generic(vec4 p)
{
    return _Generic(p, __typeof__(((void)0, (vec4){0})): 1, default: 0);
}

int main(void)
{
    char arr[1];
    int touched = 0;
    int idx = 0;
    struct pair s = { 3, 5 };
    void (*fp)(void) = target;
    struct { int bits: _Generic(({ 0; }), default: 3); } bf;

    (fp ? target : target)();
    (fp ? fp : fp)();
    if (called != 2) return 1;
    if (!_Generic(1 ? target : target, void (*)(void): 1, default: 0))
        return 2;

    if (!_Generic(0 ? arr : arr, char *: 1, default: 0))
        return 3;
    if (!_Generic(0 ? &arr[0] : arr, char *: 1, default: 0))
        return 4;
    if (!_Generic((__typeof__((0, arr)) *)0, char **: 1, default: 0))
        return 5;

    if (!_Generic(0 ? (long volatile *)0 : (long const *)0,
                  long const volatile *: 1, default: 0))
        return 6;
    if (!_Generic(0 ? (int volatile *)0 : (void const *)1,
                  void volatile const *: 1, default: 0))
        return 7;
    if (!_Generic(0 ? (long *)0 : (void *)0, long *: 1, default: 0))
        return 8;
    if (!_Generic(0 ? (int volatile *)0 : (void const *)0,
                  void volatile const *: 1, default: 0))
        return 9;
    if (!_Generic(1 ? (void *)(idx * 0LL) : &idx, void *: 1, default: 0))
        return 10;

    if (!_Generic(0 ? (int (*)[4])0 : (int (*)[])0,
                  int (*)[4]: 1, default: 0))
        return 11;
    if (!_Generic(0 ? (int (*)[])0 : (int (*)[4])0,
                  int (*)[4]: 1, default: 0))
        return 12;
    if (!_Generic(0 ? ar : (int (*)[4])0, int (*)[4]: 1, default: 0))
        return 13;
    if (!_Generic(0 ? (int (*)[4])0 : ar, int (*)[4]: 1, default: 0))
        return 14;

    if (!_Generic((__typeof__((int const)((int const){42})) *)0,
                  int *: 1, default: 0))
        return 15;

    _Generic((touched = 1, 0), int: 0, default: 0);
    if (touched != 0) return 16;

    if (member_sum(&s, 1) != 8) return 17;
    if (array_param_generic((int[4]){1, 2, 3, 4}) != 1) return 19;
    bf.bits = 2;
    if (bf.bits != 2) return 20;
    return 0;
}
