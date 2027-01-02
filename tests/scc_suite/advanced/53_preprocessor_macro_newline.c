/* M6 preprocessor regression: a macro name at the end of a physical line
   followed by '(' on the next line must still form a macro invocation.
   Covers direct function-like macros, object-macro aliases that expand to a
   function-like macro, and arguments split across multiple physical lines. */

int printf(const char *fmt, ...);

#define DOUBLE(x) ((x) * 2)
#define ALIAS DOUBLE
#define COMBINE(a, b) ((a) * 10 + (b))

int main(void)
{
    int a = DOUBLE
        (5);
    int b = ALIAS
        (7);
    int c = COMBINE
        (
            1,
            2
        );

    if (a != 10 || b != 14 || c != 12)
        return 1;
    printf("ok\n");
    return 0;
}
