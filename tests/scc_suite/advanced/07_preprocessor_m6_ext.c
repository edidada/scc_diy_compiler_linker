/* M6 preprocessor regression: GNU attribute tolerance and named variadic macros. */
typedef unsigned short u16;
typedef unsigned char u8;

typedef union packed_a {
    u16 u;
    u8 b[2];
} __attribute__((packed)) packed_a;

typedef union __attribute__((packed)) packed_b {
    u16 u;
    u8 b[2];
} packed_b;

extern int attribute_probe(void) __attribute__((stdcall));
int __attribute__((stdcall)) attribute_probe(void)
{
    return 7;
}

#define ATTR __attribute__((__noinline__))
int ATTR attribute_target(void)
{
    return 42;
}

#define SCC_SUM(first, rest...) ((first) + (rest))
#define SCC_TAIL_STRING(first, rest...) #rest
#define SCC_CONCAT(first, rest...) first ## rest

int main(void)
{
    int SCC_CONCAT(local_, value) = 5;
    char *tail = SCC_TAIL_STRING(skip, z);
    int (*fp)(void) = attribute_target;

    if (SCC_SUM(1, 2 + 3) != 6)
        return 1;
    if (tail[0] != 'z')
        return 2;
    if (local_value != 5)
        return 3;
    if (attribute_probe() != 7)
        return 4;
    if (((ATTR int (*)(void))fp)() != 42)
        return 5;
    if (sizeof(packed_a) != sizeof(packed_b) || sizeof(packed_a) != 2)
        return 6;
    return 0;
}
