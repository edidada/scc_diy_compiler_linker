/* M7 type-system regression: C11 _Generic selection with lvalue conversion,
 * qualifier-aware pointer matching, typedef function pointers, struct tag
 * identity, suffixed integer literals and long expression promotion. */
#include <stddef.h>

struct a { int a; };
struct b { int a; };
typedef int (*fptr)(int);

static int side_effects;
static int bump(void) { side_effects = side_effects + 1; return 99; }
static int foo(int i) { return i; }
static int a_f(void) { return 20; }
static int b_f(void) { return 10; }

int main(void)
{
    const int a = 0;
    const int * const ptr = &a;
    const char *ti = "x";
    const unsigned char *up = (const unsigned char *)ti;
    const signed char *sp = (const signed char *)ti;
    struct b titi;
    long l = 2;
    int i;
    int arr[4];

    i = _Generic(a, int: a_f, const int: b_f)();
    if (i != 20) return 1;
    i = _Generic(ptr, int *: 1, int * const: 2, default: 20);
    if (i != 20) return 2;
    i = _Generic(ti, const unsigned char *: 1, const char *: 4, char *: 3,
                 const signed char *: 2);
    if (i != 4) return 3;
    i = _Generic(up, const unsigned char *: 1, const char *: 4, char *: 3,
                 const signed char *: 2);
    if (i != 1) return 4;
    i = _Generic(sp, const unsigned char *: 1, const char *: 4, char *: 3,
                 const signed char *: 2);
    if (i != 2) return 5;
    i = _Generic("17, io", char *: 3, const char *: 1);
    if (i != 3) return 6;
    i = _Generic(titi, struct a: 1, struct b: 2, default: 20);
    if (i != 2) return 7;
    i = _Generic(a, char: 1, int[4]: 2, default: 5);
    if (i != 5) return 8;
    i = _Generic(17, int: 1, int **: 2);
    if (i != 1) return 9;
    i = _Generic(17L, int: 1, long: 2, long long: 3);
    if (i != 2) return 10;
    i = _Generic(17LL, int: 1, long: 2, long long: 3);
    if (i != 3) return 11;
    i = _Generic(i + 2L, long: 1, int: 2, long long: 3);
    if (i != 1) return 12;
    i = _Generic(l, long: 1, int: 2);
    if (i != 1) return 13;
    i = _Generic(foo, fptr: 3, int: 4);
    if (i != 3) return 14;
    i = _Generic(a, const char *: 1, default: 8, int: 123);
    if (i != 123) return 15;
    i = _Generic((arr), int[4]: 1, int *: 2, default: 3);
    if (i != 2) return 16;
    i = _Generic(1, int: 7, default: bump());
    if (i != 7 || side_effects != 0) return 17;
    i = _Generic(1, default: bump(), int: 7);
    if (i != 7 || side_effects != 0) return 18;
    return 0;
}
