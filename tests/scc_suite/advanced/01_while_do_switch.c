/* Feature probe: while / do-while / switch */
int main()
{
    int i;
    int s;

    i = 0;
    s = 0;
    while (i < 5)
    {
        s = s + i;
        i = i + 1;
    }
    do
    {
        s = s + 1;
    } while (s < 20);

    switch (s)
    {
    case 20:
        printf("twenty\n");
        break;
    default:
        printf("other=%d\n", s);
        break;
    }
    return 0;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}