#include <stdio.h>

#define ZERO 0
#define ADD(X, Y) ((X) + (Y))
#define JOIN(a, b) a ## b
#define SHOW(x) #x
#define CALL(FUN, ...) FUN(__VA_ARGS__)

#if defined(ZERO) && ZERO == 0
#define SELECTED 3
#else
#error ZERO should be defined as 0
#endif

int JOIN(my, func)(int x)
{
	return x + SELECTED;
}

int main(void)
{
	int v;
	v = ADD(2, 3);
	printf("%s %d\n", SHOW(hello), CALL(myfunc, v));
	return 0;
}
