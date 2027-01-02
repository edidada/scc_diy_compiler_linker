/* Parameter names are visible in later parameter array bounds (M7/M8). */
int proto(int n, int (*p)[n], int m, int (*q)[n][m]);

int check_bounds(int n, int (*row)[n], int m, int plane[][m])
{
    return n + m + (row != 0) + (plane != 0);
}

int main(void)
{
    int data[4][3];
    int n = 4;
    int m = 3;
    int (*p)[n] = data;
    int (*q)[n][m] = &data;
    if (proto(n, p, m, q) != 0)
        return 1;
    if (check_bounds(n, p, m, data) != 9)
        return 2;
    return 0;
}

int proto(int n, int (*p)[n], int m, int (*q)[n][m])
{
    return (n == 4 && m == 3 && p != 0 && q != 0) ? 0 : 1;
}
