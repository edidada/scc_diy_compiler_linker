/* Tentative definitions and repeated file-scope declarations (M7). */
int tent_zero;
int tent_zero;
int tent_then_init;
int tent_then_init = 5;
int init_then_tent = 7;
int init_then_tent;
int tent_array[3];
int tent_array[3];
static int static_tent;
static int static_tent = 9;

int main(void)
{
    if (tent_zero != 0)
        return 1;
    if (tent_then_init != 5)
        return 2;
    if (init_then_tent != 7)
        return 3;
    if (sizeof(tent_array) != 12 || tent_array[2] != 0)
        return 4;
    if (static_tent != 9)
        return 5;
    printf("OK\n");
    return 0;
}
