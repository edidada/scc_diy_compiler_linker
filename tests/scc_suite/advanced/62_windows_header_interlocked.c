/* M6 header regression: builtin windows.h provides pointer interlocked
 * exchange/compare-exchange helpers on every SCC target.  The GCC oracle
 * branch supplies an equivalent local fallback because host headers do not
 * ship windows.h on Linux/macOS. */
#if defined(__SCC_ELF__) || defined(__SCC_MACHO__) || defined(__SCC_PE__)
#include <windows.h>
#else
typedef void *PVOID;
typedef unsigned long ULONG_PTR;
static PVOID __scc_InterlockedExchangePointer(PVOID volatile *t, PVOID v)
{
    PVOID old = *t;
    *t = v;
    return old;
}
static PVOID __scc_InterlockedCompareExchangePointer(PVOID volatile *t, PVOID x, PVOID c)
{
    PVOID old = *t;
    if (*t == c)
        *t = x;
    return old;
}
#define InterlockedExchangePointer(t,v) __scc_InterlockedExchangePointer((t),(v))
#define InterlockedCompareExchangePointer(t,x,c) __scc_InterlockedCompareExchangePointer((t),(x),(c))
#define InterlockedCompareExchangePointerAcquire(t,x,c) __scc_InterlockedCompareExchangePointer((t),(x),(c))
#define InterlockedCompareExchangePointerRelease(t,x,c) __scc_InterlockedCompareExchangePointer((t),(x),(c))
#endif

static int a, b, c;
int main(void)
{
    PVOID volatile slot = &a;
    PVOID old;

    if (sizeof(PVOID) != sizeof(void *) || sizeof(ULONG_PTR) != 8)
        return 1;

    old = InterlockedExchangePointer(&slot, &b);
    if (old != &a || slot != &b)
        return 2;

    old = InterlockedCompareExchangePointer(&slot, &c, &b);
    if (old != &b || slot != &c)
        return 3;

    old = InterlockedCompareExchangePointer(&slot, &a, &b);
    if (old != &c || slot != &c)
        return 4;

    old = InterlockedCompareExchangePointerAcquire(&slot, &a, &c);
    if (old != &c || slot != &a)
        return 5;

    old = InterlockedCompareExchangePointerRelease(&slot, &b, &a);
    if (old != &a || slot != &b)
        return 6;

    return 0;
}
