/* M7 regression: runtime VLA sizeof and dynamic array strides. */
static int dim_calls;

static int dim(int x)
{
    dim_calls = dim_calls + 1;
    return x;
}

static int row_bytes(int n, int (*row)[n])
{
    return (int)sizeof(*row);
}

static int plane_bytes(int n, int m, int (*plane)[n][m])
{
    return (int)sizeof(*plane);
}

int main(void)
{
    int n = 4;
    int m = 3;
    int a[n];
    int b[n + 1][m + 2];
    int i, j;
    int (*pa)[n] = &a;
    int (*pb)[n + 1][m + 2] = &b;
    int count, idx;
    int *slots[3];

    if (sizeof(int[n]) != 16)
        return 1;
    if (sizeof(a) != 16)
        return 2;
    if (sizeof(b) != 5 * 5 * 4)
        return 3;
    if (sizeof(*b) != 5 * 4)
        return 4;
    if (sizeof(char[2][n]) != 8)
        return 5;

    for (i = 0; i < 5; i = i + 1)
        for (j = 0; j < 5; j = j + 1)
            b[i][j] = i * 10 + j;
    if (b[0][0] != 0 || b[0][4] != 4 || b[3][4] != 34 || b[4][1] != 41)
        return 6;

    if (row_bytes(n, pa) != 16)
        return 7;
    if (plane_bytes(n + 1, m + 2, pb) != 100)
        return 8;

    dim_calls = 0;
    {
        int c[dim(2 + 3)];
        c[0] = 7;
        if (c[0] != 7 || dim_calls != 1)
            return 9;
    }

    count = 3;
    idx = 0;
    while (count > 0) {
        int v[dim(2)];
        v[0] = count;
        v[1] = -count;
        slots[idx] = v;
        idx = idx + 1;
        count = count - 1;
    }
    if (dim_calls != 4)
        return 11;
    if (slots[0] == 0 || slots[2] == 0)
        return 12;
    return 0;
}
