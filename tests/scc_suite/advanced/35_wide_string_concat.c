typedef int wchar_t;
typedef unsigned short char16_t;
typedef unsigned int char32_t;

static char narrow_concat[] = "\x9" "0";
static wchar_t wide_concat[] = L"abc" "def";
static wchar_t wide_escapes[] = L"\343\201\202";
static wchar_t narrow_then_wide[] = "あ" L"";
static wchar_t escape_then_wide[] = "\343\201\202" L"";
static char16_t utf16_text[] = u"🍣";
static char32_t utf32_text[] = U"🍣";
static char u8_text[] = u8"aé";

int main(void)
{
    if (sizeof(L'\0') != 4 || sizeof(u'\0') != 2 || sizeof(U'\0') != 4) return 1;
    if (sizeof(L"abc" "def") != 28) return 2;
    if (sizeof(u"abc" "def") != 14) return 3;
    if (sizeof(U"abc") != 16) return 4;
    if (sizeof("a" "b" L"c") != 16) return 5;
    if (sizeof(narrow_concat) != 3 || narrow_concat[0] != 9 || narrow_concat[1] != '0') return 6;
    if (wide_concat[0] != L'a' || wide_concat[5] != L'f' || wide_concat[6] != 0) return 7;
    if (wide_escapes[0] != 0343 || wide_escapes[1] != 0201 || wide_escapes[2] != 0202) return 8;
    if (sizeof(narrow_then_wide) != 8 || narrow_then_wide[0] != 0x3042 || narrow_then_wide[1] != 0) return 9;
    if (escape_then_wide[0] != 0343 || escape_then_wide[1] != 0201 || escape_then_wide[2] != 0202) return 10;
    if ((u'\xffff' >> 15) != 1 || (U'\xffffffff' >> 31) != 1 || L'\xffffffff' != -1) return 11;
    if (u'🍣' != 62307 || U'🍣' != 127843 || L'🍣' != 127843) return 12;
    if (sizeof(utf16_text) != 6 || utf16_text[0] != 0xD83C || utf16_text[1] != 0xDF63 || utf16_text[2] != 0) return 13;
    if (sizeof(utf32_text) != 8 || utf32_text[0] != 0x1F363 || utf32_text[1] != 0) return 14;
    if (sizeof(u8_text) != 4) return 15;
    {
        wchar_t lw[] = L"hi";
        if (sizeof(lw) != 12 || lw[0] != 'h' || lw[1] != 'i' || lw[2] != 0) return 16;
    }
    return 0;
}
