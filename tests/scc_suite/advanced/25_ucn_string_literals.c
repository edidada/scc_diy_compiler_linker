/* M6 lexer regression: C99 universal character names in narrow and wide
 * string literals.  \u/\U escapes must become UTF-8 in narrow strings and
 * the corresponding code points in wide strings, matching literal UTF-8. */
extern int printf(const char *, ...);

static const char ucn_narrow[] = "\u010dau, sv\u011bte";
static const char utf8_narrow[] = "čau, světe";
static const char ucn_astral[] = "\U0001F600";
static const char utf8_astral[] = "\xf0\x9f\x98\x80";

static const int ucn_wide[] = L"\u4f60\u597d\u00a2\u20ac";
static const int utf8_wide[] = L"你好¢€";
static const int astral_wide[] = L"\U0001F600";

int main(void)
{
    int i;

    if (sizeof(ucn_narrow) != sizeof(utf8_narrow))
        return 1;
    for (i = 0; i < (int)sizeof(ucn_narrow); i = i + 1)
    {
        if (ucn_narrow[i] != utf8_narrow[i])
            return 2;
    }

    if (sizeof(ucn_astral) != 5 || sizeof(utf8_astral) != 5)
        return 3;
    for (i = 0; i < 5; i = i + 1)
    {
        if (ucn_astral[i] != utf8_astral[i])
            return 4;
    }

    if (sizeof(ucn_wide) / sizeof(ucn_wide[0]) !=
        sizeof(utf8_wide) / sizeof(utf8_wide[0]))
        return 5;
    for (i = 0; i < (int)(sizeof(ucn_wide) / sizeof(ucn_wide[0])); i = i + 1)
    {
        if (ucn_wide[i] != utf8_wide[i])
            return 6;
    }
    if (ucn_wide[0] != 0x4f60 || ucn_wide[1] != 0x597d ||
        ucn_wide[2] != 0x00a2 || ucn_wide[3] != 0x20ac || ucn_wide[4] != 0)
        return 7;
    if (sizeof(astral_wide) != 8 || astral_wide[0] != 0x1f600 || astral_wide[1] != 0)
        return 8;

    printf("%s %04X\n", ucn_narrow, (unsigned)ucn_wide[0]);
    return 0;
}
