/* M6 preprocessor/header regression: GNU line markers, pthread.h size_t and
 * pointer-size predefined macro. */
#include <pthread.h>

static int same_text(const char *a, const char *b)
{
    while (*a && *a == *b)
    {
        a = a + 1;
        b = b + 1;
    }
    return *a == *b;
}

#line 500 "virtual_gnu_line.c"
int line_after_line = __LINE__;
const char *file_after_line = __FILE__;

# 200 "gnu_marker_file.c" 2 3
int line_after_marker = __LINE__;
const char *file_after_marker = __FILE__;
#if __LINE__ != 202
#error "GNU line marker should update __LINE__"
#endif

# 300
int line_after_marker_no_name = __LINE__;
const char *file_after_marker_no_name = __FILE__;
#if __LINE__ != 302
#error "GNU line marker without file should keep __FILE__"
#endif

#if !defined(__SIZEOF_POINTER__)
#error "__SIZEOF_POINTER__ should be defined"
#endif
#if __SIZEOF_POINTER__ != 8
#error "__SIZEOF_POINTER__ should be 8 on the LP64 target"
#endif

int main(void)
{
    size_t header_size = sizeof(size_t);
    pthread_t self_id = 0;

    if (header_size != 8 || sizeof(self_id) != 8)
        return 1;
    if (line_after_line != 500)
        return 2;
    if (!same_text(file_after_line, "virtual_gnu_line.c"))
        return 3;
    if (line_after_marker != 200)
        return 4;
    if (!same_text(file_after_marker, "gnu_marker_file.c"))
        return 5;
    if (line_after_marker_no_name != 300)
        return 6;
    if (!same_text(file_after_marker_no_name, "gnu_marker_file.c"))
        return 7;
    return 0;
}
