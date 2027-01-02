/* M7/M8: sizeof/_Alignof/typeof operands are not evaluated. */
int main(void)
{
    int x = 1;
    int y = 4;

    if (sizeof(x = 2) != 4)
        return 1;
    if (x != 1)
        return 2;
    if (sizeof(x = 3) != 4)
        return 3;
    if (x != 1)
        return 4;
    if (__alignof__(x = y) != 4)
        return 5;
    if (x != 1)
        return 6;
    if (sizeof(y ? (x = 7) : (x = 8)) != 4)
        return 7;
    if (x != 1)
        return 8;
    {
        int a[3];
        if (sizeof(a[x = 2]) != 4)
            return 9;
        if (x != 1)
            return 10;
    }
    if (sizeof(struct { int a; char b; }) != 8)
        return 11;
    return 0;
}
