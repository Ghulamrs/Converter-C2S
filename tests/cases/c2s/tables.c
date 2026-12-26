#include <stdio.h>
#include <string.h>
const int DAYS = 3;
enum colour { red, green = 5, blue };
char day[3][10] = {"Monday", "Tuesday", "Wednesday"};
char *month[] = {"January", "Feb", "March"};
int main(void)
{
    char copy[20], other[20];
    char box[2][8];
    enum colour paint = blue;
    int i;
    for (i = 0; i < DAYS; i++) printf("%s %s \n", day[i], month[i]);
    strcpy(copy, day[1]);
    strcat(copy, "!");
    strcpy(other, copy);
    printf("%s %d \n", copy, strcmp(copy, other) == 0);
    strcpy(box[0], "one");
    strcpy(box[1], box[0]);
    box[1][0] = 'O';
    printf("%s %s \n", box[0], box[1]);
    printf("%d %d %d \n", red, green, paint);
    printf("[%s]\n", copy);
    printf("%s, %s and %c.\n", day[0], day[2], 'z');
    return 0;
}
