/* Bubble sort over signed integers */
void bubble_sort(int *a, int n)
{
    int i;
    int j;
    int t;

    for (i = 0; i < n; i = i + 1)
    {
        for (j = 0; j < n - 1 - i; j = j + 1)
        {
            if (a[j] > a[j + 1])
            {
                t = a[j];
                a[j] = a[j + 1];
                a[j + 1] = t;
            }
        }
    }
}

void print_array(int *a, int n)
{
    int i;

    for (i = 0; i < n; i = i + 1)
        printf("%d ", a[i]);
    printf("\n");
}

int main()
{
    int a[10];
    int i;

    a[0] = 42;
    a[1] = -7;
    a[2] = 19;
    a[3] = 0;
    a[4] = 100;
    a[5] = -55;
    a[6] = 8;
    a[7] = 8;
    a[8] = 3;
    a[9] = -1;

    print_array(a, 10);
    bubble_sort(a, 10);
    print_array(a, 10);
    return 0;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}