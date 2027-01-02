#include <stdint.h>
#include <stdbool.h>
#include <stdalign.h>
#include <stdnoreturn.h>

#ifdef __DATE__
#define HAVE_DYNAMIC_PREDEFS 1
#else
#define HAVE_DYNAMIC_PREDEFS 0
#endif

static int slen(const char *s) { int n = 0; while (s[n]) n = n + 1; return n; }
static int seq(const char *a, const char *b) {
    int i = 0;
    while (a[i] && a[i] == b[i]) i = i + 1;
    return (unsigned char)a[i] - (unsigned char)b[i];
}

#define STR(x) #x
#define M12 foo
#define M13(x) STR(x)
#define M14(x) M13(x. M12)
#define M15(x) M13(x.M12)

#define INIT(first, ...) { first __VA_OPT__(,) __VA_ARGS__ }
#define ADD(first, ...) (first __VA_OPT__(+) __VA_ARGS__)
static int one(int a) { return a; }
static int two(int a, int b) { return a * 10 + b; }
#define SELECT_CALL(first, ...) one(first, ## __VA_ARGS__)
#define SELECT_PAIR(x, ...) pair_dispatch(x, ## __VA_ARGS__)
static int pair_dispatch(int a, ...) { return a; }
#define COMMA_PASTE(x, y) (1, ##x y)

int main(void) {
    int ok = 1;
    int a[] = INIT(1);
    int b[] = INIT(1, 2, 3);

    ok = ok && HAVE_DYNAMIC_PREDEFS;
    ok = ok && (slen(__DATE__) == 11);
    ok = ok && (slen(__TIME__) == 8);
    ok = ok && (slen(__TIMESTAMP__) == 24);
    ok = ok && (slen(__BASE_FILE__) > 0);
    ok = ok && (seq(__FILE__, __BASE_FILE__) == 0);
#if !defined(__DATE__) || !defined(__TIME__) || !defined(__TIMESTAMP__) || !defined(__BASE_FILE__)
    ok = 0;
#endif

    ok = ok && (seq(M15(bar), "bar.foo") == 0);
    ok = ok && (seq(M14(bar), "bar. foo") == 0);

    ok = ok && (sizeof(a) == sizeof(int));
    ok = ok && (sizeof(b) == 3 * sizeof(int));
    ok = ok && (a[0] == 1) && (b[0] == 1) && (b[1] == 2) && (b[2] == 3);
    ok = ok && (ADD(5) == 5);
    ok = ok && (ADD(5, 7) == 12);
    ok = ok && (SELECT_CALL(4) == 4);
    ok = ok && (COMMA_PASTE(, 3) == 3);
    ok = ok && (SELECT_PAIR(6) == 6) && (SELECT_PAIR(6, 9) == 6);
    ok = ok && (one(4) == 4) && (two(3, 4) == 34);
    ok = ok && _Generic(true, int: 1, default: 0);
    ok = ok && (sizeof(uint32_t) == 4);

    return ok ? 0 : 1;
}
