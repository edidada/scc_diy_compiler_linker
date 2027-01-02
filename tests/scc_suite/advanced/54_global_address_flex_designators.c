/* M7 initializer regression: global address constants, designator brace
   elision and flexible array member initialization. */

int printf(const char *fmt, ...);

int arr[4] = {10, 20, 30, 40};
int *p_arr = arr + 2;
int *p_arr_rev = 2 + arr;
char msg[] = "hello";
char *p_msg = msg + 1;
struct S { int a; char b; } st = {7, 'x'};
char *p_st_b = &st.b;
struct S table[2] = {{1, 'a'}, {2, 'b'}};
char *p_table_b = &table[1].b;
long addr_long = (long)arr;
char *table_addrs[] = {msg + 0, msg + 2, &st.b};

struct Flex { int n; char s[]; };
struct Flex gf = {3, "abc"};

int mixed[2][3] = {1, 2, 3, 4, 5, 6, [0][1] = 7, 8, [0] = 9, [0] = 10, 11,
                    [1][0] = 12};
char desig[] = {[10 - 3] = 1, 2, 3};

int main(void)
{
    int empty[3] = {};
    if (sizeof(gf) != 4)
        return 1;
    if (gf.n != 3 || gf.s[0] != 'a' || gf.s[1] != 'b' ||
        gf.s[2] != 'c' || gf.s[3] != '\0')
        return 2;
    if (p_arr[0] != 30 || p_arr[1] != 40)
        return 3;
    if (p_arr_rev[0] != 30 || p_arr_rev[1] != 40)
        return 4;
    if (p_msg[0] != 'e' || p_msg[3] != 'o' || p_msg[4] != '\0')
        return 5;
    if (*p_st_b != 'x' || *p_table_b != 'b')
        return 6;
    if (addr_long != (long)arr)
        return 7;
    if (table_addrs[0][0] != 'h' || table_addrs[1][0] != 'l' ||
        *table_addrs[2] != 'x')
        return 8;
    if (mixed[0][0] != 10 || mixed[0][1] != 11 || mixed[0][2] != 8 ||
        mixed[1][0] != 12 || mixed[1][1] != 5 || mixed[1][2] != 6)
        return 9;
    if (sizeof(desig) != 10 || desig[7] != 1 || desig[8] != 2 ||
        desig[9] != 3)
        return 10;
    if (empty[0] != 0 || empty[2] != 0)
        return 11;
    printf("ok\n");
    return 0;
}
