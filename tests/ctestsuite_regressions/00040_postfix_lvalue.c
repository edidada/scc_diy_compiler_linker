#include <stdio.h>

int main()
{
    int a[2];
    int old;

    a[0] = 10;
    a[1] = 20;
    old = a[0]++;
    if (old != 10 || a[0] != 11 || a[1] != 20)
        return 1;
    printf("postfix ok\n");
    return 0;
}
