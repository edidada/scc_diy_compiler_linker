/* Forward-declared functions called before their definitions in the same unit */
int add(int a, int b), sub(int a, int b);

int main()
{
    printf("add=%d sub=%d\n", add(7, 3), sub(7, 3));
    return add(1, 2) - sub(5, 2);
}

int add(int a, int b)
{
    return a + b;
}

int sub(int a, int b)
{
    return a - b;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}
