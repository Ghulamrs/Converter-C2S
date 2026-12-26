#include <stdio.h>
int uses = 1;
int include = 2;
int fun = 3;
int real = 4;
int prec(int to) { return to + 1; }
int main(void)
{
    int e = 5, pi = 6, c = 7, row = 8, len = 9, open = 10, readall = 11, max = 12, step = 13;
    printf("%d %d %d %d %d \n", uses, include, fun, real, prec(1));
    printf("%d %d %d %d %d %d %d %d %d \n", e, pi, c, row, len, open, readall, max, step);
    return 0;
}
