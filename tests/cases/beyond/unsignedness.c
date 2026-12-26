#include <stdio.h>
int main(void)
{
    /* In C -1 becomes the largest unsigned there is, and the answer is 0. */
    printf("%d\n", -1 < 1u);
    return 0;
}
