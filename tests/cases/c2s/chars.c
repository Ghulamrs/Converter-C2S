#include <stdio.h>
#include <string.h>
#include <ctype.h>
int vowels(char s[])
{
    int n = 0, i;
    for (i = 0; s[i] != '\0'; i++) {
        switch (s[i]) {
        case 'a': case 'e': case 'i': case 'o': case 'u': n++; break;
        default: break;
        }
    }
    return n;
}
int main(void)
{
    char s[20] = "education";
    char c = 'x';
    int k = 'A';
    s[0] = 'E';
    printf("%s %d \n", s, vowels(s));
    printf("%c %d %c \n", c, k, k);
    if (c == 'x' && s[1] == 'd') printf("yes \n");
    if (c > 'a') printf("after \n");
    c = 'q';
    printf("%c %d \n", c, c == 'q');
    printf("%d \n", (int)strlen(s));
    printf("%d %d \n", isalpha('z') != 0, toupper('b'));
    printf("tab\there \"quoted\" back\\slash \n");
    return 0;
}
