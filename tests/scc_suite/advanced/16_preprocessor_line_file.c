/* M6 preprocessor regression: #line updates both __LINE__ and __FILE__. */
static int same_text(const char *a, const char *b)
{
    while (*a && *a == *b)
    {
        a = a + 1;
        b = b + 1;
    }
    return *a == *b;
}

#line 500 "virtual_line_file.c"
int line_after_500 = __LINE__;
const char *file_after_500 = __FILE__;
#if __LINE__ != 502
#error "#line should advance __LINE__"
#endif
#if !defined(__FILE__)
#error "__FILE__ should be defined"
#endif

#line 700
int line_keep_name = __LINE__;
const char *file_keep_name = __FILE__;

#line 900 "other_line_file.c"
int line_other_file = __LINE__;
const char *file_other_file = __FILE__;
#if __LINE__ != 902
#error "second #line should update __LINE__"
#endif

int main(void)
{
    if (line_after_500 != 500)
        return 1;
    if (!same_text(file_after_500, "virtual_line_file.c"))
        return 2;
    if (line_keep_name != 700)
        return 3;
    if (!same_text(file_keep_name, "virtual_line_file.c"))
        return 4;
    if (line_other_file != 900)
        return 5;
    if (!same_text(file_other_file, "other_line_file.c"))
        return 6;
    return 0;
}
