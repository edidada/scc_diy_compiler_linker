/* M6 standard-header regression: minimal headers expose fixed-width integer
 * types, setjmp/pthread/semaphore ABI buffer sizes and common macros without
 * requiring any external library calls at link time. */
#include <stdint.h>
#include <stddef.h>
#include <limits.h>
#include <float.h>
#include <errno.h>
#include <setjmp.h>
#include <pthread.h>
#include <semaphore.h>
#include <sys/mman.h>

int main(void)
{
    if (sizeof(int8_t) != 1 || sizeof(uint8_t) != 1)
        return 1;
    if (sizeof(int16_t) != 2 || sizeof(uint16_t) != 2)
        return 2;
    if (sizeof(int32_t) != 4 || sizeof(uint32_t) != 4)
        return 3;
    if (sizeof(int64_t) != 8 || sizeof(uint64_t) != 8)
        return 4;
    if (sizeof(intptr_t) != 8 || sizeof(uintptr_t) != 8)
        return 5;

    if (sizeof(jmp_buf) != 200 || sizeof(sigjmp_buf) != 200)
        return 6;
    if (sizeof(pthread_cond_t) != 48 || sizeof(pthread_condattr_t) != 4)
        return 7;
    if (sizeof(pthread_mutex_t) != 40 || sizeof(pthread_attr_t) != 56)
        return 8;
    if (sizeof(sem_t) != 32)
        return 9;

    if (INT_MAX != 2147483647 || CHAR_BIT != 8)
        return 10;
    if (DBL_DIG != 15 || FLT_DIG != 6)
        return 11;
    if (EINVAL != 22 || EINTR != 4)
        return 12;

#if !defined(__has_include)
    return 13;
#endif
#if !__has_include(<pthread.h>)
    return 14;
#endif
#if !__has_include(<sys/mman.h>)
    return 15;
#endif
    return 0;
}
