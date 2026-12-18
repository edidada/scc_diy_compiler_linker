/* Negative test: use of an undeclared identifier must be rejected */
int main()
{
    int a;
    a = b + 1;
    return a;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}