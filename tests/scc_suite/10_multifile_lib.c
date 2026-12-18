/* Library translation unit for the separate compilation test */
int add(int a, int b)
{
    return a + b;
}

int mul(int a, int b)
{
    return a * b;
}

int sum_to(int n)
{
    int i;
    int s;

    s = 0;
    for (i = 1; i <= n; i = i + 1)
        s = s + i;
    return s;
}