/* Separate compilation and linking across two translation units */
int add(int a, int b);
int mul(int a, int b);
int sum_to(int n);

int main()
{
    int i;

    printf("add(17,25)=%d\n", add(17, 25));
    printf("mul(6,7)=%d\n", mul(6, 7));
    for (i = 1; i <= 5; i = i + 1)
        printf("sum_to(%d)=%d\n", i, sum_to(i));
    return 0;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}