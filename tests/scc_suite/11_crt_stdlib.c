/* Calling msvcrt functions: strlen/strcmp/strcpy/malloc/free */
int strlen(char *s);
int strcmp(char *a, char *b);
char *strcpy(char *dst, char *src);
void *malloc(int size);
void free(void *p);

int main()
{
    char *buf;
    char *src;
    int n;

    src = "hello-crt";
    n = strlen(src);
    printf("strlen=%d cmp=%d\n", n, strcmp(src, "hello-crt"));

    buf = malloc(n + 1);
    strcpy(buf, src);
    printf("copy=%s cmp2=%d\n", buf, strcmp(buf, "abc"));
    free(buf);
    return 0;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}