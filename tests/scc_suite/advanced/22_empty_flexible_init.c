/* Aggregate-initializer regression: GNU empty initializer for an unsized
 * array infers a zero-length array, and flexible array members contribute
 * zero size to their enclosing struct while still accepting initializers. */
struct flex {
    int head;
    int tail[];
};

int empty_global[] = {};

static struct flex flex_global = { 7, {} };

int main(void)
{
    struct flex local = { 3 };
    static struct flex flexible_static = { 5, { 9 } };

    if (sizeof(empty_global) != 0)
        return 1;
    if (sizeof(struct flex) != sizeof(int))
        return 2;
    if (flex_global.head != 7)
        return 3;
    if (local.head != 3)
        return 4;
    if (flexible_static.head != 5)
        return 5;
    return 0;
}
