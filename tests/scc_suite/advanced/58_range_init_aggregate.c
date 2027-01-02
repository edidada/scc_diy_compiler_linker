/* M7 initializer regression: static/global GNU range designators with
 * braced aggregate and compound-literal element initializers. */
#ifdef __SCC_PE__
int main(void)
{
    return 0;
}
#else
struct pair {
    int x;
    int y;
};

static struct pair pairs[] = {
    [0 ... 2] = { 7, 9 },
    [3] = { 11, 13 },
};

static int matrix[][2] = {
    [0 ... 3] = { 3, 4 },
};

int printf(const char *fmt, ...);

int main(void)
{
    int i;
    for (i = 0; i <= 2; i++)
        if (pairs[i].x != 7 || pairs[i].y != 9)
            return 1;
    if (pairs[3].x != 11 || pairs[3].y != 13)
        return 2;
    for (i = 0; i < 4; i++)
        if (matrix[i][0] != 3 || matrix[i][1] != 4)
            return 3;
    printf("ok\n");
    return 0;
}
#endif
