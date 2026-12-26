#include <stdio.h>
#include <string.h>
int ticket(void) { static int next = 100; static char tag[] = "T"; next++; if (next == 102) tag[0] = 'U'; printf("%s%c \n", tag, tag[0]); return next; }
int other(void) { static int next = 7; next = next * 2; return next; }
int sumup(int v[], int n) { int k, s = 0; for (k = 0; k < n; k++) s += v[k]; return s; }
int main(void)
{
    int i, j, total = 0;
    for (i = 0; i < 3; i++) {
        int bag[4] = {1, 2};
        int cell[2][2] = {{0}};
        char word[8] = "abc";
        char row[2][4] = {"x", "yy"};
        bag[i] += 10;
        cell[1][i % 2] = i;
        word[0] = 'A' + i;
        row[0][0] = 'z';
        printf("%d %d %d %d \n", bag[0], bag[1], bag[2], bag[3]);
        printf("%d %d \n", cell[1][0], cell[1][1]);
        printf("%s %s \n", word, row[0]);
        total = total + sumup(bag, 4);
    }
    printf("%d %d %d \n", total, ticket(), 5);
    ticket();
    printf("%d %d \n", other(), 1);
    j = ticket();
    printf("%d %d \n", j, other());
    return 0;
}
