/*
 * Multi-suite regression (TinyCC/chibicc):
 * - decimal floating constants without a dot/exponent but with f suffix (100f)
 * - sizeof has unsigned long (size_t) type and shifts logically
 * - conditional operator promotes char/short operands to int
 * - block-scope function declarations and extern declarations hide locals
 */
int gi = 11;

static int scoped_fn(int x)
{
    return x;
}

int main(void)
{
    float f = 100f;
    if (f != 100.0f)
        return 1;
    if (sizeof(1 ? (short)2 : (char)3) != 4)
        return 2;
    if ((1 ? (short)2 : (char)3) != 2)
        return 3;
    if ((sizeof(char) << 31 >> 31) != 1)
        return 4;

    {
        int scoped_fn = 44;
        int gi = 33;
        if (scoped_fn != 44 || gi != 33)
            return 5;
        {
            int scoped_fn(int);
            extern int gi;
            if (scoped_fn(22) != 22)
                return 6;
            if (gi != 11)
                return 7;
            gi = 22;
        }
        if (scoped_fn != 44 || gi != 33)
            return 8;
    }
    if (gi != 22)
        return 9;
    return 0;
}
