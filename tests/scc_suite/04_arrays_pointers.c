/* Arrays, pointer arithmetic and in-place algorithms */
void swap(int *a, int *b)
{
    int t;

    t = *a;
    *a = *b;
    *b = t;
}

int sum_array(int *p, int n)
{
    int s;
    int i;

    s = 0;
    for (i = 0; i < n; i = i + 1)
        s = s + p[i];
    return s;
}

void reverse(int *p, int n)
{
    int i;
    int j;
    int t;

    i = 0;
    j = n - 1;
    for (i = 0; i < j; i = i + 1)
    {
        t = p[i];
        p[i] = p[j];
        p[j] = t;
        j = j - 1;
    }
}

int main()
{
    int a[8];
    int b[2][3];
    int i;
    int j;
    int *p;

    for (i = 0; i < 8; i = i + 1)
        a[i] = (i + 1) * 3;

    printf("sum=%d\n", sum_array(a, 8));
    reverse(a, 8);
    for (i = 0; i < 8; i = i + 1)
        printf("%d ", a[i]);
    printf("\n");

    swap(&a[0], &a[7]);
    p = &a[0];
    printf("a0=%d a7=%d\n", *p, *(p + 7));

    for (i = 0; i < 2; i = i + 1)
        for (j = 0; j < 3; j = j + 1)
            b[i][j] = i * 10 + j;

    p = &b[0][0];
    printf("bflat:");
    for (i = 0; i < 6; i = i + 1)
        printf(" %d", *(p + i));
    printf("\n");
    return 0;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}