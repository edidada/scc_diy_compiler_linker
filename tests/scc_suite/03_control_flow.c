/* Branching, nested loops, break and continue */
int classify(int n)
{
    if (n < 0)
        return -1;
    else if (n == 0)
        return 0;
    else if (n % 2 == 0)
        return 1;
    else
        return 2;
}

int collatz_steps(int n)
{
    int steps;

    steps = 0;
    for (n = n; n != 1; )
    {
        if (n % 2 == 0)
            n = n / 2;
        else
            n = 3 * n + 1;
        steps = steps + 1;
    }
    return steps;
}

int main()
{
    int i;
    int j;

    for (i = -3; i <= 3; i = i + 1)
        printf("%d:%d\n", i, classify(i));

    for (i = 0; i < 5; i = i + 1)
    {
        for (j = 0; j < 10; j = j + 1)
        {
            if (j == 2)
                continue;
            if (j == 6)
                break;
            printf("%d,%d ", i, j);
        }
        printf("\n");
    }

    printf("collatz(27)=%d\n", collatz_steps(27));
    return 0;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}