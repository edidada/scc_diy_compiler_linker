/* C strings, char arrays and character constants */
int my_strlen(char *s)
{
    int n;

    n = 0;
    for (n = 0; s[n] != 0; n = n + 1)
    {
    }
    return n;
}

void my_strcpy(char *dst, char *src)
{
    int i;

    i = 0;
    for (i = 0; src[i] != 0; i = i + 1)
        dst[i] = src[i];
    dst[i] = 0;
}

int main()
{
    char buf[32];
    char t;
    int n;
    int i;

    my_strcpy(buf, "scc-compiler");
    n = my_strlen(buf);
    printf("len=%d str=%s\n", n, buf);

    i = 0;
    for (i = 0; i < n / 2; i = i + 1)
    {
        t = buf[i];
        buf[i] = buf[n - 1 - i];
        buf[n - 1 - i] = t;
    }
    printf("rev=%s\n", buf);
    printf("chars=%c%c%c\n", 'A', 'z', '0');
    printf("codes=%d,%d,%d\n", 'A', 'z', '0');
    return 0;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}