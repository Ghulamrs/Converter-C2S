#include <stdio.h>
int first(int n)
{
    while (1) {
        if (n % 7 == 0) return n;
        n++;
    }
}
int pick(int n)
{
    switch (n) {
    case 1: return 10;
    case 2: return 20;
    default: return 30;
    }
}
int sign(int n) { if (n < 0) return -1; else if (n == 0) return 0; else return 1; }
int main(void)
{
    printf("%d %d %d %d %d \n", first(15), pick(1), pick(2), pick(9), sign(-4));
    return 0;
}
