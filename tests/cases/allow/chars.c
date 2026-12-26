#include <stdio.h>
#include <string.h>
#include <ctype.h>
int count[26];
char upper(char c) { return toupper(c); }
int code(int k) { return k + 1; }
char next(char c) { if (c == 'z') return 'a'; return c + 1; }
double mean(double v[], int n) { double s = 0; int i; for (i = 0; i < n; i++) s = s + v[i]; return s / n; }
int find(const char *s, char c) { int i; for (i = 0; s[i]; i++) if (s[i] == c) return i; return -1; }
void show(const char *title, char rows[][8], int n) { int i; for (i = 0; i < n; i++) printf("%s %s \n", title, rows[i]); }
int main(void)
{
    char line[40] = "the quick fox";
    char names[3][8] = {"ab", "cd"};
    const char *greet = "hey you";
    double v[] = {1, 2.5, 4};
    int i, code_ = 'c', k;
    char c = 'b';
    for (i = 0; i < (int)strlen(line); i++) if (line[i] >= 'a' && line[i] <= 'z') count[line[i] - 'a']++;
    printf("%d %d %d \n", count['t' - 'a'], count['h' - 'a'], count[4]);
    k = c;
    printf("%d %c %c \n", k, upper(c), next(c));
    printf("%d %d \n", code(c), code('c'));
    c = code_;
    c++;
    c += 2;
    printf("%c %d \n", c, find(greet, 'y'));
    printf("%.3f \n", mean(v, 3));
    strcpy(names[2], "ef");
    show("row", names, 3);
    show(greet, names, 1);
    c = i > 3 ? 'y' : 'n';
    printf("%c \n", c);
    i = 65;
    printf("%c %d \n", i, 'A' == i);
    line[3] = 0;
    printf("%s %d \n", line, (int)strlen(line));
    line[0] = line[1] = 'h';
    printf("%s \n", line);
    return 0;
}
