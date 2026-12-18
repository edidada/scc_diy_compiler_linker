/* Sieve of Eratosthenes up to 100 */
int main()
{
    int flags[101];
    int i;
    int j;
    int count;

    for (i = 0; i <= 100; i = i + 1)
        flags[i] = 1;
    flags[0] = 0;
    flags[1] = 0;

    for (i = 2; i * i <= 100; i = i + 1)
    {
        if (flags[i] == 1)
        {
            for (j = i * i; j <= 100; j = j + i)
                flags[j] = 0;
        }
    }

    count = 0;
    for (i = 0; i <= 100; i = i + 1)
    {
        if (flags[i] == 1)
        {
            printf("%d ", i);
            count = count + 1;
        }
    }
    printf("\ncount=%d\n", count);
    return 0;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}