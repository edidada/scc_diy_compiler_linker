/*
 * C11 _Static_assert declaration regression:
 * - file-scope declarations, including type expressions that are parsed but
 *   not emitted as runtime code
 * - block-scope declarations and nested blocks
 * - constant expressions with arithmetic, relational and conditional operators
 */
_Static_assert(1, "global constant assertion");
_Static_assert(sizeof(int) == 4, "int size assertion");
struct Pair { int a, b; };
_Static_assert(sizeof(struct Pair) >= 2 * sizeof(int), "struct size assertion");

int main(void)
{
    _Static_assert(2 + 2 == 4, "arithmetic assertion");
    _Static_assert(1 ? 1 : 0, "conditional assertion");
    {
        _Static_assert(3 < 4 && 5 != 4, "relational assertion");
    }
    return 0;
}
