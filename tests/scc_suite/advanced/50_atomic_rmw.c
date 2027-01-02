/* M6 standard-header regression: stdatomic.h read-modify-write operations,
 * compare-exchange, exchange, atomic_flag and repeated pthread/stdatomic
 * header inclusion. */
#include <pthread.h>
#include <stdatomic.h>
#include <pthread.h>
#include <stdatomic.h>

int main(void)
{
    int x = 5;
    int expected;
    unsigned char uc = 250;
    atomic_flag flag = ATOMIC_FLAG_INIT;

    if (atomic_fetch_add_explicit(&x, 3, memory_order_relaxed) != 5 || x != 8)
        return 1;
    if (atomic_fetch_sub_explicit(&x, 2, memory_order_relaxed) != 8 || x != 6)
        return 2;
    if (atomic_fetch_or_explicit(&x, 1, memory_order_relaxed) != 6 || x != 7)
        return 3;
    if (atomic_fetch_xor_explicit(&x, 3, memory_order_relaxed) != 7 || x != 4)
        return 4;
    if (atomic_fetch_and_explicit(&x, 6, memory_order_relaxed) != 4 || x != 4)
        return 5;
    if (atomic_add_fetch_explicit(&x, 5, memory_order_relaxed) != 9 || x != 9)
        return 6;
    if (atomic_exchange(&x, 12) != 9 || x != 12)
        return 7;

    expected = 12;
    if (!atomic_compare_exchange_weak(&x, &expected, 20) ||
        x != 20 || expected != 12)
        return 8;
    expected = 99;
    if (atomic_compare_exchange_strong(&x, &expected, 30) ||
        x != 20 || expected != 20)
        return 9;

    if (atomic_flag_test_and_set(&flag) != 0 ||
        atomic_flag_test_and_set(&flag) != 1)
        return 10;
    atomic_flag_clear(&flag);
    if (atomic_flag_test_and_set(&flag) != 0)
        return 11;

    if (atomic_fetch_add(&uc, 10) != 250 || uc != 4)
        return 12;
    if (!atomic_is_lock_free(&x))
        return 13;
    return 0;
}
