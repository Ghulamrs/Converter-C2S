#include <stdio.h>
const double RATE = 1.5;
const char MARK = '#';
int main(void)
{
    char who[] = "Omar";
    int n = 3;
    printf("Hello, %s!\n", who);
    printf("%c%c%c %s%s\n", 'a', 'b', MARK, who, who);
    printf("%s=%c;%s\n", who, 'x', "end");
    printf("a  b   %s   c\n", who);
    printf("  lead %s\n", who);
    printf("%s\n\n%s\n", who, who);
    printf("100%% %s 5%%\n", who);
    printf("%d %.2f %c \n", n, RATE, MARK);
    printf("two\nlines %s\nthree\n", who);
    printf("\t%s\t%s\n", who, who);
    return 0;
}
