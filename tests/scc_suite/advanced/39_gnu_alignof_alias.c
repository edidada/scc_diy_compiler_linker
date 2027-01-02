/* M6: GNU __alignof__/__alignof keyword aliases for _Alignof. */
int main(void)
{
    double d = 0;
    int i = 0;

    if (__alignof(double) != 8)
        return 1;
    if (__alignof__(double) != 8)
        return 2;
    if (__alignof(int) != 4)
        return 3;
    if (__alignof__(i) != 4)
        return 4;
    if (__alignof__(d) != 8)
        return 5;
    return 0;
}
