#pragma once

#define FLAG
#ifdef FLAG
int ok = 1;
#else
#error FLAG must be defined
#endif
#undef FLAG
#ifndef FLAG
int still_ok = 1;
#else
#error FLAG must be undefined
#endif

#if 0
#error inactive branch
#elif (2 + 2 * 3) == 8
int selected = 1;
#else
#error bad arithmetic
#endif

#line 500
#if __LINE__ != 500
#error __LINE__ expansion mismatch
#endif

int main(void)
{
	if (ok + still_ok + selected != 3)
		return 1;
	return 0;
}
