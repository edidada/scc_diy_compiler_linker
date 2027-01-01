/* M6 preprocessor regression: function-like macro invocations may span
 * physical lines, logical line numbering must stay intact, and # must
 * preserve the original token spacing when stringifying raw arguments. */
#define STR(x) #x
#define CALL(x) STR(x)
#define ADD(a, b) ((a) + (b))

static int streq(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a = a + 1;
        b = b + 1;
    }
    return *a == *b;
}

int main(void)
{
    int before = __LINE__;
    int value = ADD(
        20,
        22
    );
    int after = __LINE__;

    const char *s1 = STR(foo(1, 2) + bar);
    const char *s2 = STR(!flag);
    const char *s3 = CALL(alpha + beta);
    const char *s4 = STR(a+b);

    if (value != 42)
        return 1;
    if (after - before != 5)
        return 2;
    if (!streq(s1, "foo(1, 2) + bar"))
        return 3;
    if (!streq(s2, "!flag"))
        return 4;
    if (!streq(s3, "alpha + beta"))
        return 5;
    if (!streq(s4, "a+b"))
        return 6;
    return 0;
}
