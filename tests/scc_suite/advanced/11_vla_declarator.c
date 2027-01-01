/* M7/M8 regression: constant array dimensions using &&, ||, ?: and
   minimal variable-length array declaration parsing. */

static int test_constant_dims(void)
{
    int a[1 && 1];
    int b[1 || 1];
    int c[1 ? 1 : 1];
    a[0] = 3;
    b[0] = 4;
    c[0] = 5;
    return a[0] + b[0] + c[0];
}

static int test_vla_decl(int argc)
{
    char test[argc];
    test[0] = 'x';
    return test[0] == 'x';
}

int main(void)
{
    if (test_constant_dims() != 12)
        return 1;
    if (!test_vla_decl(2))
        return 2;
    return 0;
}
