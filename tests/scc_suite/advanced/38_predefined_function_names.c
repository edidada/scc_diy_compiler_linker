/* M6: C99 __func__ and GNU __FUNCTION__/__PRETTY_FUNCTION__ names. */
static int same_text(const char *a, const char *b)
{
    while (*a && *a == *b)
    {
        a = a + 1;
        b = b + 1;
    }
    return *a == *b;
}

static const char *helper_name(void)
{
    return __func__;
}

static int helper_size(void)
{
    return sizeof(__func__);
}

#define CURRENT_NAME __FUNCTION__

int main(void)
{
    if (!same_text(helper_name(), "helper_name"))
        return 1;
    if (helper_size() != 12)
        return 2;
    if (!same_text(__func__, "main"))
        return 3;
    if (!same_text(__FUNCTION__, "main"))
        return 4;
    if (!same_text(__PRETTY_FUNCTION__, "main"))
        return 5;
    if (sizeof(__func__) != 5)
        return 6;
    if (!same_text(CURRENT_NAME, "main"))
        return 7;
    return 0;
}
