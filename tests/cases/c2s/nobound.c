#include <stdio.h>
int primes[] = {2, 3, 5, 7};
char name[] = "Omar";
int table[][2] = {{1, 2}, {3, 4}, {5, 6}};
int main(void)
{
    int i;
    for (i = 0; i < 4; i++) printf("%d \n", primes[i]);
    printf("%s \n", name);
    printf("%d \n", table[2][1]);
    return 0;
}
