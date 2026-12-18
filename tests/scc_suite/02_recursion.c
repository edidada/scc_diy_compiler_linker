/* Recursion, mutual recursion and deep call chains */
int fib(int n)
{
    if (n < 2)
        return n;
    return fib(n - 1) + fib(n - 2);
}

int gcd(int a, int b)
{
    if (b == 0)
        return a;
    return gcd(b, a % b);
}

int power(int base, int exp)
{
    if (exp == 0)
        return 1;
    return base * power(base, exp - 1);
}

int sum_digits(int n)
{
    if (n < 10)
        return n;
    return n % 10 + sum_digits(n / 10);
}

int main()
{
    int i;

    for (i = 0; i <= 12; i = i + 1)
        printf("fib(%d)=%d\n", i, fib(i));
    printf("gcd(1071,462)=%d\n", gcd(1071, 462));
    printf("power(2,10)=%d\n", power(2, 10));
    printf("sum_digits(123456789)=%d\n", sum_digits(123456789));
    return 0;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}