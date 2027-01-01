/* M7/M8 regression: abstract function declarators in parameter lists and
   ELF temp-slot reuse across many expressions in one function. */

typedef int (*fptr1)();
typedef int (*fptr2)(int x);
typedef int (*fptr3)(int);
typedef int (*fptr4[4])(int);
typedef int (*fptr5)(fptr1);

int f1(int (), int);
int f2(int (int x), int);
int f3(int (int), int);
int f4(int (*[4])(int), int);
int f5(int (int()), fptr1);
int f8(int ([4]), int);

static int inc(int x)
{
    return x + 1;
}

static int double_it(int x)
{
    return x + x;
}

int f1(fptr1 fp, int i)
{
    return (*fp)(i);
}

int f2(fptr2 fp, int i)
{
    return (*fp)(i);
}

int f3(fptr3 fp, int i)
{
    return (*fp)(i);
}

int f4(fptr4 fp, int i)
{
    return (*fp[i])(i);
}

int f5(fptr5 fp, fptr1 i)
{
    return fp(i);
}

#define SLOT_PTYPE(M) (((M) < 0 || -(M) < 0 ? -1 : 1) * (int)sizeof((M) + 0))
#define SLOT_CHECK(X, T) do { \
    int a = SLOT_PTYPE(X); \
    int b = SLOT_PTYPE((X) << (T)1); \
    if (a != b) return 20; \
} while (0)
#define SLOT_TEST1(X, T) do { SLOT_CHECK(X, T); SLOT_CHECK(X, unsigned T); } while (0)
#define SLOT_TEST2(X) do { \
    SLOT_TEST1((X), short); \
    SLOT_TEST1((X), int); \
    SLOT_TEST1((X), long); \
    SLOT_TEST1((X), long long); \
} while (0)
#define SLOT_TEST3(X, T) do { SLOT_TEST2((T)(X)); SLOT_TEST2((unsigned T)(X)); } while (0)
#define SLOT_TEST4(X) do { \
    SLOT_TEST3((X), short); \
    SLOT_TEST3((X), int); \
    SLOT_TEST3((X), long); \
    SLOT_TEST3((X), long long); \
} while (0)

static int slot_stress(void)
{
    SLOT_TEST4(1);
    SLOT_TEST4(-1);
    return 0;
}

int main(void)
{
    int v = f1(inc, 7);
    if (v != 8)
        return 1;
    if (f2(double_it, 6) != 12)
        return 2;
    if (f3(inc, 9) != 10)
        return 3;
    if (slot_stress() != 0)
        return 4;
    return 0;
}
