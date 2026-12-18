/* Structs, arrays of structs, nested structs and sizeof/alignment */
struct point
{
    int x;
    int y;
};

struct rect
{
    struct point tl;
    struct point br;
};

int rect_area(struct rect *r)
{
    int w;
    int h;

    w = r->br.x - r->tl.x;
    h = r->br.y - r->tl.y;
    return w * h;
}

int main()
{
    struct point pts[3];
    struct rect r;
    struct rect *pr;
    int i;

    for (i = 0; i < 3; i = i + 1)
    {
        pts[i].x = i + 1;
        pts[i].y = (i + 1) * 10;
    }
    for (i = 0; i < 3; i = i + 1)
        printf("pt%d=(%d,%d)\n", i, pts[i].x, pts[i].y);

    r.tl.x = 1;
    r.tl.y = 2;
    r.br.x = 11;
    r.br.y = 22;
    pr = &r;
    printf("area=%d\n", rect_area(pr));
    printf("sizes=%d,%d,%d,%d\n",
           sizeof(char), sizeof(short), sizeof(int), sizeof(struct rect));
    return 0;
}

void _entry()
{
    int ret;
    ret = main();
    exit(ret);
}