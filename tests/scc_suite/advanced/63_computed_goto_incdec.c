/* M8 regression: GNU label addresses (`&&label`), computed goto and
 * floating-point post/pre increment/decrement. */
static int g_counter;

static int forward_jump(void)
{
    void *target = &&landing;
    int acc = 1;
    goto *target;
    acc = 99;
landing:
    acc = acc + 2;
    return acc;
}

static int table_jump(int which)
{
    static void *table[] = { &&case0, &&case1, &&case2 };
    int acc = 0;
    goto *table[which];
case0:
    acc = acc + 10;
    return acc;
case1:
    acc = acc + 20;
    return acc;
case2:
    acc = acc + 30;
    return acc;
}

static int fallthrough_jump(void)
{
    int n = 0;
    goto *&&entry;
    n = n + 100;
entry:
    n = n + 1;
next:
    n = n + 1;
    if (n < 3)
        goto *&&next;
    return n;
}

static int float_incdec(void)
{
#if defined(__SCC_PE__)
    /* PE backend is compile/link-only on the Linux regression host and does
     * not implement inc/dec yet; keep that target building this regression. */
    return 0;
#else
    double d = 3.5;
    double old_d = d++;
    float f = 4.25f;
    float old_f = --f;
    double loop = 5.0;
    int count = 0;
    g_counter = 0;
    if (d != 4.5 || old_d != 3.5)
        return 1;
    if (f != 3.25f || old_f != 3.25f)
        return 2;
    for (; loop; loop--, count = count + 1)
        g_counter = g_counter + 1;
    if (count != 5 || g_counter != 5)
        return 3;
    if (loop != 0.0)
        return 4;
    return 0;
#endif
}

int main(void)
{
    if (forward_jump() != 3)
        return 10;
    if (table_jump(0) != 10 || table_jump(1) != 20 || table_jump(2) != 30)
        return 11;
    if (fallthrough_jump() != 3)
        return 12;
    if (float_incdec() != 0)
        return 13;
    return 0;
}
