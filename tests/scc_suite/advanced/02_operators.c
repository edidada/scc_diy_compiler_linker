/* Feature probe: ++/--, compound assignment, ternary and logical/bitwise ops */
int main()
{
    int a;
    int b;

    a = 1;
    a += 2;
    a++;
    b = 8;
    b >>= 1;
    printf("a=%d b=%d\n", a, b);
    printf("ternary=%d\n", a > 2 ? 10 : 20);
    printf("logic=%d\n", (a > 0 && a < 100) || 0);
    printf("bit=%d\n", (1 << 4) | 3);
    return 0;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}