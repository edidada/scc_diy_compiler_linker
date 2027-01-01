#include <wchar.h>

typedef struct s s;
struct s { struct s1 { int s; } s; } s2;

typedef struct { int c[2]; int b, e; } PT;
PT cases[] = { 1, 2, 3, 4, 5, 6, 7, 8 };

struct U { int a, b; union { int c; int d; }; struct { int x, y; } p; };
struct U u = { 1, 2, 3, { 4, 5 } };

struct CL { int a; int b; };
struct CL *gcl = &(struct CL){ 3, 4 };

#define SCC_CAT2(a,b) a##b
#define SCC_CAT(a,b) SCC_CAT2(a,b)
#define AB(x) SCC_CAT(x,y)
#define SCC_P(A,B) A ## B
#define SCC_Q(A,B) A ## B+
#define SCC_ADD(a,b,c) a b c

int main()
{
    wchar_t s[] = L"hi你好";

    if (s[0] != 'h' || s[1] != 'i' || s[2] != 0x4F60 || s[3] != 0x597D || s[4] != 0)
        return 1;
    if (sizeof(cases) / sizeof(cases[0]) != 2)
        return 2;
    if (cases[1].c[0] != 5 || cases[1].e != 8)
        return 3;
    s2.s.s = 7;
    if (s2.s.s != 7)
        return 4;
    if (u.a != 1 || u.b != 2 || u.c != 3 || u.d != 3 || u.p.x != 4 || u.p.y != 5)
        return 5;
    {
        int sum = 0;
        for (int i = 0; i < 4; i = i + 1)
            sum = sum + i;
        if (sum != 6)
            return 6;
    }
    if (gcl->a != 3 || gcl->b != 4)
        return 7;
    {
        struct CL *lcl = &(struct CL){ 5, 6 };
        if (lcl->a != 5 || lcl->b != 6)
            return 8;
    }
    {
        int xy = 42;
        if (SCC_CAT(A,B)(x) != 42)
            return 9;
    }
    {
        int SCC_P(scc_,bob) = 42;
        int jim = 21;
        if (scc_bob != 42)
            return 10;
        jim = 60 SCC_Q(+,)3;
        if (jim != 63)
            return 11;
        if (SCC_ADD(1,+,2) SCC_ADD(+,,) SCC_ADD(,2,*) SCC_ADD(,7,) SCC_ADD(,,) != 17)
            return 12;
    }
    return 0;
}
