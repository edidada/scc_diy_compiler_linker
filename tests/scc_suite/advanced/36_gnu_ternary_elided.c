static int calls;

static int next_value(int v)
{
    calls = calls + 1;
    return v;
}

int main(void)
{
    int x = 3;
    char *p = "ok";
    int *q = 0;

    if ((3 ?: 5) != 3) return 1;
    if ((0 ?: 5) != 5) return 2;
    if (((x = x + 1) ?: 10) != 4 || x != 4) return 3;
    calls = 0;
    if ((next_value(7) ?: 9) != 7 || calls != 1) return 4;
    calls = 0;
    if ((next_value(0) ?: 9) != 9 || calls != 1) return 5;
    if ((p ?: "no")[0] != 'o') return 6;
    if ((0 ?: p)[1] != 'k') return 7;
    if ((q ?: &x) != &x) return 8;
    x = 0;
    if ((x ?: 12) + 1 != 13) return 9;
    if (sizeof(3 ?: 5) != sizeof(int)) return 10;
    return 0;
}
