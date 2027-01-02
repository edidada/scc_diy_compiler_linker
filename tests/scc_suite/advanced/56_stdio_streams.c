/* M6 standard-header regression: stdio stream pointers must use the
 * target's real libc symbols (Darwin exposes __stdoutp/__stdinp/__stderrp),
 * and a global function pointer initialized to an external libc function
 * must resolve through the platform relocation/binding path. */
#if defined(__SCC_PE__)
int printf(const char *, ...);
#else
#include <stdio.h>
int (*scc_fprintf_ptr)(FILE *, const char *, ...) = &fprintf;
#endif

int main(void)
{
#if defined(__SCC_PE__)
    printf("ok\n");
#else
    if (!stdin || !stdout || !stderr)
        return 1;
    scc_fprintf_ptr(stdout, "ok\n");
    fflush(stdout);
#endif
    return 0;
}
