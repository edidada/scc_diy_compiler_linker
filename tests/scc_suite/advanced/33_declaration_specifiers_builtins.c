#include <stddef.h>

struct Inner {
    int x;
    int y;
};

struct Outer {
    char c;
    struct Inner in;
    int arr[3];
};

extern _Noreturn void decl_noreturn_only(void);
_Thread_local int tls_counter = 9;
_Atomic int atomic_value = 11;

inline int inline_add(int a, int b) {
    return a + b;
}

static int compat_fn_a(int x) { return x; }
static int compat_fn_b(int x) { return x; }

int main(void) {
    int ok = 1;
    const implicit_const = 5;
    volatile implicit_volatile = 6;
    auto implicit_auto = 7;
    register implicit_register = 8;
    int base = 12;
    int * restrict rp = &base;

    ok = ok && (implicit_const == 5);
    ok = ok && (implicit_volatile == 6);
    ok = ok && (implicit_auto == 7);
    ok = ok && (implicit_register == 8);
    ok = ok && (*rp == 12);
    ok = ok && (tls_counter == 9);
    ok = ok && (atomic_value == 11);
    ok = ok && (inline_add(3, 4) == 7);

    ok = ok && (_Alignof(char) == 1);
    ok = ok && (_Alignof(short) == 2);
    ok = ok && (_Alignof(int) == 4);
    ok = ok && (_Alignof(double) == 8);
    ok = ok && (_Alignof(int[3]) == 4);
    ok = ok && (_Alignof(base) == 4);

    ok = ok && (offsetof(struct Outer, c) == 0);
    ok = ok && (offsetof(struct Outer, in.x) == 4);
    ok = ok && (offsetof(struct Outer, in.y) == 8);
    ok = ok && (offsetof(struct Outer, arr[2]) == 20);
    ok = ok && (__builtin_offsetof(struct Inner, y) == 4);

    ok = ok && __builtin_types_compatible_p(int, int);
    ok = ok && __builtin_types_compatible_p(const int, int);
    ok = ok && !__builtin_types_compatible_p(int, long);
    ok = ok && !__builtin_types_compatible_p(int *, const int *);
    ok = ok && __builtin_types_compatible_p(int (*)(int), int (*)(int));
    ok = ok && !__builtin_types_compatible_p(int (*)(int), int (*)(double));
    ok = ok && __builtin_types_compatible_p(int (*)(...), int (*)(...));
    ok = ok && !__builtin_types_compatible_p(int (*)(...), int (*)(void));
    ok = ok && !__builtin_types_compatible_p(struct { int a; }, struct { int a; });

    /* Function compatibility also accepts different function symbols of the same type. */
    ok = ok && __builtin_types_compatible_p(typeof(compat_fn_a), typeof(compat_fn_b));

    return ok ? 0 : 1;
}
