/* M6/M7 GNU attribute regression: packed and aligned attributes on
 * structure definitions (before/after the body), typedefs, type-name and
 * declarator attributes, and standalone attribute statements. */
#define OFF(t, m) __builtin_offsetof(t, m)

struct plain_pack_post {
    char a;
    int b;
} __attribute__((packed));

struct __attribute__((packed)) plain_pack_pre {
    char a;
    int b;
};

struct plain_aligned_pre {
    int a;
} __attribute__((aligned(8)));

struct __attribute__((aligned(16))) plain_aligned_after {
    char a;
    int b;
} __attribute__((packed));

typedef struct {
    char a;
    int b[2];
} __attribute__((packed)) packed_typedef;

int main(void)
{
    int __attribute__((aligned(16))) i8;
    int aligned_local __attribute__((aligned(8)));
    goto done;
done:
    __attribute__((unused));

    if (sizeof(struct plain_pack_post) != 5) return 1;
    if (sizeof(struct plain_pack_pre) != 5) return 2;
    if (OFF(struct plain_pack_post, b) != 1) return 3;
    if (OFF(struct plain_pack_pre, b) != 1) return 4;
    if (sizeof(packed_typedef) != 9) return 5;
    if (OFF(packed_typedef, b) != 1) return 6;
    if (sizeof(struct plain_aligned_pre) != 8) return 7;
    if (_Alignof(struct plain_aligned_pre) != 8) return 8;
    if (sizeof(struct plain_aligned_after) != 16) return 9;
    if (_Alignof(struct plain_aligned_after) != 16) return 10;
    if (OFF(struct plain_aligned_after, b) != 1) return 11;
    if (__alignof__(i8) != 16) return 12;
    if (__alignof__(aligned_local) != 8) return 13;
    return 0;
}
