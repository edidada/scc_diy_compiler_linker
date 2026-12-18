/* Negative test: missing semicolon must be rejected */
int main()
{
    int a;
    a = 1
    return a;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}