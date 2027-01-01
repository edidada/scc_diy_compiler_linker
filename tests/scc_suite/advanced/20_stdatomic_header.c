/* M6 standard-header regression: minimal stdatomic.h must provide C11 atomic
 * type aliases, fence entry points, and the GCC-style load/store/compare-exchange
 * builtins used by tests relying on atomics without a thread runtime. */
#include <stdatomic.h>

int main(void)
{
    int values[2] = { 7, 8 };
    int index = 0;
    int value = 0;
    int expected = 3;
    int success;
    void (*fence)(memory_order) = &atomic_signal_fence;
    int *ptr = &value;

    atomic_store(&value, 12);
    if (atomic_load(&value) != 12)
        return 1;
    atomic_init(&value, 3);
    if (value != 3)
        return 2;

    __atomic_store_n(&values[index], 42, memory_order_seq_cst);
    index = index + 1;
    if (index != 1 || values[0] != 42 || values[1] != 8)
        return 3;
    if (__atomic_load_n(&values[0], memory_order_acquire) != 42)
        return 4;

    success = __atomic_compare_exchange_n(ptr, &expected, 10, 0,
                                          __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    if (success != 1 || value != 10 || expected != 3)
        return 5;
    expected = 5;
    success = __atomic_compare_exchange_n(ptr, &expected, 20, 0,
                                          __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    if (success != 0 || value != 10 || expected != 10)
        return 6;

    fence(memory_order_seq_cst);
    atomic_thread_fence(memory_order_seq_cst);
    __atomic_signal_fence(__ATOMIC_RELEASE);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);

    if (atomic_load(&value) != 10)
        return 7;
    return 0;
}
