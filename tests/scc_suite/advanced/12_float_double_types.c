/* Minimal float/double declaration and storage regression.
 * Covers sizeof, global/local initialization, struct fields and comparisons
 * using integer-valued constants (no floating-point arithmetic required).
 */
static double g_double = 7;
static float g_float = 3;

struct mixed {
    int tag;
    float f;
    double d;
};

int main(void)
{
    struct mixed m;
    float f = 5;
    double d = 100;

    if (sizeof(float) != 4)
        return 1;
    if (sizeof(double) != 8)
        return 2;
    if (g_double != 7 || g_float != 3)
        return 3;
    if (!(d > 1) || d < 1)
        return 4;
    if (f != 5)
        return 5;

    m.tag = 9;
    m.f = 4;
    m.d = 11;
    if (m.tag != 9 || m.f != 4 || m.d != 11)
        return 6;

    return 0;
}
