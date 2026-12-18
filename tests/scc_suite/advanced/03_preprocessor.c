/* Feature probe: preprocessor (#include, #define) */
#include <stdio.h>
#define LIMIT 5

int main()
{
    int i;

    for (i = 0; i < LIMIT; i++)
        printf("%d ", i);
    printf("\n");
    return 0;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}