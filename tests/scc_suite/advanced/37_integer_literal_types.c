/* Multi-suite regression: width/sign selection for 64-bit integer literals. */
int main(void)
{
    if ((0xffffffffffffffffl >> 63) != 1)
        return 1;
    if ((0xffffffffffffffffll >> 63) != 1)
        return 2;
    if (sizeof(0xffffffffffffffffll) != 8)
        return 3;
    if ((0xffffffffffffffffll >> 1) != 0x7fffffffffffffffULL)
        return 4;
    if ((18446744073709551615 >> 63) != -1)
        return 5;
    if (sizeof(18446744073709551615) != 8)
        return 6;
    return 0;
}
