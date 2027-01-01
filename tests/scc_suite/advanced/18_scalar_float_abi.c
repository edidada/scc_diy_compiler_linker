int printf(const char *fmt, ...);

#if defined(__SCC_PE__)

int main(void)
{
    /* PE backend still lacks scalar floating-point code generation. */
    return 0;
}

#else

float addf(float a, float b) { return a + b; }
double addd(double a, double b) { return a + b; }
float half(float x) { return x * 0.5f; }
double square(double x) { return x * x; }
int take_char(char c) { return c; }

int main(void)
{
    float x = 1.5f;
    double y = 2.25;
    float z = addf(x, 3.25f);
    double w = addd(y, 4.5);
    double v = square(addd(1.5, 1.5));
    printf("%d %d %.2f %.2f %.2f %.2f\n", x > 1, y < 3, z, w, half(7.0f), v);
    printf("%d %d %d %d %d %.3f\n", (int)-1.9, (int)2.9, 'a', 0b1010, take_char(98), (double)z);
    printf("%.1f %.1f\n", (double)(int)3.75f, -2.5);
    return 0;
}

#endif
