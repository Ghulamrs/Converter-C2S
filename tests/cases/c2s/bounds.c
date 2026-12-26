#include <stdio.h>
int limit = 6;
int shrink(void) { limit = limit - 1; return limit; }
int main(void)
{
    int i, n = 6, step = 1;
    for (i = 0; i < n; i++) { n = n - 1; printf("%d %d \n", i, n); }
    for (i = 0; i < 9; i++) { printf("i %d \n", i); i = i + 2; }
    for (i = 0; i < limit; i++) { shrink(); printf("limit %d \n", i); }
    for (i = 0; i < 20; i += step) { step = step + 1; printf("step %d \n", i); }
    for (i = 0; i < shrink() + 3; i++) printf("call %d \n", i);
    return 0;
}
