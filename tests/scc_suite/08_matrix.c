/* 3x3 matrix multiplication */
int main()
{
    int a[3][3];
    int b[3][3];
    int c[3][3];
    int i;
    int j;
    int k;

    for (i = 0; i < 3; i = i + 1)
    {
        for (j = 0; j < 3; j = j + 1)
        {
            a[i][j] = i * 3 + j + 1;
            b[i][j] = (i + 1) * 2 - j;
        }
    }

    for (i = 0; i < 3; i = i + 1)
    {
        for (j = 0; j < 3; j = j + 1)
        {
            c[i][j] = 0;
            for (k = 0; k < 3; k = k + 1)
                c[i][j] = c[i][j] + a[i][k] * b[k][j];
        }
    }

    for (i = 0; i < 3; i = i + 1)
    {
        for (j = 0; j < 3; j = j + 1)
            printf("%d ", c[i][j]);
        printf("\n");
    }
    return 0;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}