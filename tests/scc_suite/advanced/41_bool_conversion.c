/* M7/M8: C99 _Bool storage and conversion semantics. */
#include <stdbool.h>

_Bool g0 = 2;
_Bool g1 = 0.0;
_Bool g2 = 0.25;

static _Bool to_bool(long v)
{
    return v;
}

static int from_bool(_Bool b)
{
    return b;
}

int main(void)
{
    _Bool b;
    int x = 7;

    if (sizeof(_Bool) != 1)
        return 1;
    if (!true || false)
        return 2;
    if ((_Bool)0 != 0)
        return 3;
    if ((_Bool)2 != 1)
        return 4;
    if ((_Bool)0.0 != 0)
        return 5;
    if ((_Bool)(-0.0) != 0)
        return 6;
    if ((_Bool)0.1 != 1)
        return 7;
    if ((_Bool)(char)256 != 0)
        return 8;
    b = 2;
    if (b != 1)
        return 9;
    b = 0;
    if (b != 0)
        return 10;
    b = x;
    if (b != 1)
        return 11;
    if (to_bool(5) != 1)
        return 12;
    if (to_bool(0) != 0)
        return 13;
    if (from_bool(3) != 1)
        return 14;
    if (g0 != 1 || g1 != 0 || g2 != 1)
        return 15;
    {
        _Bool a[3] = { 0, 9, 0 };
        if (a[0] != 0 || a[1] != 1 || a[2] != 0)
            return 16;
    }
    return 0;
}
