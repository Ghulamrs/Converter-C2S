#include <stdio.h>
int grid[2][3] = {{1}, {2, 3}};
double flat[2][2] = {1.0, 2.0, 3.0};
int zero[3][2] = {0};
int part[5] = {1, 2};
char word[4] = {'a', 'b', 0};
int main(void)
{
    char full[3] = "xy";
    int local[2][2] = {{7, 8}, {9}};
    int i, j;
    for (i = 0; i < 2; i++) for (j = 0; j < 3; j++) printf("%d \n", grid[i][j]);
    for (i = 0; i < 2; i++) for (j = 0; j < 2; j++) printf("%.1f \n", flat[i][j]);
    for (i = 0; i < 3; i++) for (j = 0; j < 2; j++) printf("%d \n", zero[i][j]);
    for (i = 0; i < 5; i++) printf("%d \n", part[i]);
    printf("%s %s \n", word, full);
    printf("%d %d %d \n", local[0][1], local[1][0], local[1][1]);
    return 0;
}
