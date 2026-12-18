/* Arithmetic precedence and unary operators */
int compute(int a, int b)
{
    return (a + b) * (a - b) + a * b - a / b + a % b;
}

void print_expr(int a, int b)
{
    int c;

    c = a + b * 2 - 3;
    printf("c=%d\n", c);
    c = (a + b) * (2 - 3);
    printf("c=%d\n", c);
    c = -a + -b * (-2);
    printf("c=%d\n", c);
    c = compute(a, b);
    printf("compute=%d\n", c);
}

int main()
{
    int x;
    int y;

    for (x = 1; x <= 5; x = x + 1)
    {
        for (y = 1; y <= 3; y = y + 1)
        {
            print_expr(x * 4, y);
        }
    }
    return 0;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}