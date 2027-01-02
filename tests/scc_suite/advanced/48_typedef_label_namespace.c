/* Labels share a separate namespace from typedef names (M7/M8). */
typedef int foo;

int main(void)
{
    int v;
    v = 0;
    goto foo;
    v = 99;
foo:
    v = v + 1;
    {
        typedef int bar;
        goto bar;
        v = 99;
    bar:
        v = v + 2;
    }
    if (v != 3)
        return 1;
    printf("OK\n");
    return 0;
}
