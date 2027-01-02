int printf(const char *fmt, ...);

_Alignas(32) int g_aligned;

struct T {
    _Alignas(16) char a, b;
};

int main(void) {
    struct T s;
    _Alignas(16) char x, y;
    int ok = 1;

    if ((long)&g_aligned % 32 != 0) ok = 0;
    if (__alignof__(g_aligned) != 32) ok = 0;
    if ((long)&s.a % 16 != 0) ok = 0;
    if (&s.b - &s.a != 16) ok = 0;
    if (&y - &x != 16) ok = 0;
    if (_Alignof(char[3]) != 1) ok = 0;
    if (_Alignof(int[3]) != 4) ok = 0;
    if (_Alignof(struct T) != 16) ok = 0;

    printf("%d\n", ok);
    return 0;
}
