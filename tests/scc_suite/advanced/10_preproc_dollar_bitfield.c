/* M6/M7 regression: #include without whitespace, __has_include,
   __COUNTER__, #pragma once, $ identifiers, minimal bit-field parsing. */
#include<limits.h>
#include <stddef.h>
#pragma once

#define INC_NAME "limits.h"
#define $(x) ((x) + 1)

enum bf_enum { BF_ZERO = 0, BF_200 = 200 };

struct bf_struct {
    unsigned x : 3;
    enum bf_enum y : 8;
};

int $fred = 10;

int main(void)
{
    int a, b;
    struct bf_struct s;

#if !defined(__has_include)
    return 2;
#endif
#if !defined(__has_include_next)
    return 3;
#endif
#if !__has_include(<stdio.h>)
    return 4;
#endif
#if !__has_include(INC_NAME)
    return 5;
#endif

    a = __COUNTER__;
    b = __COUNTER__;
    if (b != a + 1)
        return 6;

    s.x = 5;
    s.y = BF_200;
    if (s.x != 5 || (int)s.y != 200)
        return 7;
    if ($($fred) != 11)
        return 8;

    if ((int)s.y - s.x != 195)
        return 9;
    return 0;
}
