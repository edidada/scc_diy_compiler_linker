/* M7/M8 regression: GNU statement expressions, __builtin_expect and
   builtin predefined macros used by c-testsuite and TinyCC tests2. */

typedef __SIZE_TYPE__ reg_size_t;

static int se_value(int x)
{
    int r = ({
        int t = x;
        if (t < 0)
            t = 0 - t;
        t;
    });
    return r;
}

static int se_goto_value(void)
{
    int out = ({
        int j = 1;
        if (j > 0)
            goto done;
        j = 9;
    done:
        j = j + 4;
        j;
    });
    return out;
}

static int se_void_arm(int x)
{
    int r = (1 ? x : ({
        if (x)
            return 99;
        0;
    }));
    return r;
}

static int expect_bool(int x)
{
    _Bool b = (x != 0);
    return __builtin_expect(b, 0);
}

static int size_reg(void)
{
    reg_size_t n = sizeof(int);
    if (__builtin_constant_p(5) < 0)
        return 20;
    return n == 4 ? 1 : 0;
}

int main(void)
{
    if (se_value(-7) != 7)
        return 1;
    if (se_goto_value() != 5)
        return 2;
    if (se_void_arm(3) != 3)
        return 3;
    if (expect_bool(1) != 1)
        return 4;
    if (expect_bool(0) != 0)
        return 5;
    if (size_reg() != 1)
        return 6;
    return 0;
}
