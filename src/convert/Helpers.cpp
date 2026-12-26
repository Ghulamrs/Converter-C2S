#include "Helpers.h"

#include <sstream>

namespace c2s {

namespace {

struct Helper {
    const char *name;
    const char *needs;      // other helpers
    const char *includes;
    const char *code;
};

// In the order they are written: a helper needs only those before it.
const Helper kHelpers[] = {
    {"c2s_fail", "", "stdio stdlib", R"C(static void c2s_fail(const char *at, const char *why) {
    printf("Error: %s: %s\n", at, why);
    exit(1);
}
)C"},
    {"c2s_int", "c2s_fail", "stdio", R"C(static int c2s_int(double exact, const char *op, const char *at) {
    char why[64];
    if (exact >= -2147483648.0 && exact <= 2147483647.0) return (int)exact;
    sprintf(why, "int overflow in '%s' - use real", op);
    c2s_fail(at, why);
    return 0;
}
)C"},
    {"c2s_add_int", "c2s_int", "", R"C(static int c2s_add_int(int a, int b, const char *at) { return c2s_int((double)a + b, "+", at); }
)C"},
    {"c2s_sub_int", "c2s_int", "", R"C(static int c2s_sub_int(int a, int b, const char *at) { return c2s_int((double)a - b, "-", at); }
)C"},
    {"c2s_mul_int", "c2s_int", "", R"C(static int c2s_mul_int(int a, int b, const char *at) { return c2s_int((double)a * b, "*", at); }
)C"},
    {"c2s_abs_int", "c2s_int", "", R"C(static int c2s_abs_int(int a, const char *at) { return a < 0 ? c2s_int(-(double)a, "abs", at) : a; }
)C"},
    {"c2s_div_int", "c2s_int", "", R"C(static int c2s_div_int(int a, int b, const char *at) {
    if (b == 0) c2s_fail(at, "Division by zero");
    return b == -1 ? c2s_int(-(double)a, "/", at) : a / b;
}
)C"},
    {"c2s_mod_int", "c2s_fail", "", R"C(static int c2s_mod_int(int a, int b, const char *at) {
    if (b == 0) c2s_fail(at, "Division by zero");
    return b == -1 ? 0 : a % b;
}
)C"},
    {"c2s_pow_int", "c2s_int", "", R"C(static int c2s_pow_int(int a, int b, const char *at) {
    int result = 1;
    if (b < 0) c2s_fail(at, "Negative power needs reals");
    while (b-- > 0) result = c2s_int((double)result * a, "^", at);
    return result;
}
)C"},
    {"c2s_min_int", "", "", R"C(static int c2s_min_int(int a, int b) { return a < b ? a : b; }
)C"},
    {"c2s_max_int", "", "", R"C(static int c2s_max_int(int a, int b) { return a > b ? a : b; }
)C"},
    {"c2s_min_real", "", "", R"C(static double c2s_min_real(double a, double b) { return a < b ? a : b; }
)C"},
    {"c2s_max_real", "", "", R"C(static double c2s_max_real(double a, double b) { return a > b ? a : b; }
)C"},
    {"c2s_spell", "", "stdio stdlib", R"C(static void c2s_spell(char *out, double v) {
    const double size = v < 0 ? -v : v;
    int digits = 1;
    if (v != v) sprintf(out, "nan");
    else if (size > 1.7976931348623157e308) sprintf(out, v < 0 ? "-inf" : "inf");
    else if (size < 1e16 && size >= 1e-4) {
        do sprintf(out, "%.*f", digits, v); while (strtod(out, 0) != v && ++digits < 24);
    } else if (size == 0) sprintf(out, "%.1f", v);
    else do sprintf(out, "%.*g", digits, v); while (strtod(out, 0) != v && ++digits < 18);
}
)C"},
    {"c2s_to_int", "c2s_fail c2s_spell", "stdio", R"C(static int c2s_to_int(double v, const char *at) {
    char number[400], why[440];
    if (v > -2147483649.0 && v < 2147483648.0) return (int)v;
    c2s_spell(number, v);
    sprintf(why, "Cannot convert %s to int", number);
    c2s_fail(at, why);
    return 0;
}
)C"},
    {"c2s_int_to_char", "c2s_fail", "stdio", R"C(static char c2s_int_to_char(int v, const char *at) {
    char why[64];
    if (v >= 0 && v <= 255) return (char)v;
    sprintf(why, "%d is not a char (0 to 255)", v);
    c2s_fail(at, why);
    return 0;
}
)C"},
    {"c2s_real_to_char", "c2s_fail c2s_spell", "stdio", R"C(static char c2s_real_to_char(double v, const char *at) {
    char number[400], why[440];
    if (v > -1.0 && v < 256.0) return (char)(int)v;
    c2s_spell(number, v);
    sprintf(why, "%s is not a char (0 to 255)", number);
    c2s_fail(at, why);
    return 0;
}
)C"},
    {"c2s_step", "c2s_fail", "", R"C(static int c2s_step(int by, const char *at) {
    if (by == 0) c2s_fail(at, "Step value cannot be zero");
    return by;
}
)C"},
    {"c2s_check_loop", "c2s_fail c2s_spell", "stdio", R"C(static void c2s_check_loop(double from, double to, double by, const char *at) {
    static const char *const names[] = {"start", "end", "step"};
    double values[3];
    char number[400], why[440];
    int i;
    values[0] = from;
    values[1] = to;
    values[2] = by;
    for (i = 0; i < 3; ++i) {
        if (values[i] - values[i] == 0) continue;
        c2s_spell(number, values[i]);
        sprintf(why, "Loop %s out of range: %s", names[i], number);
        c2s_fail(at, why);
    }
    if (by == 0) c2s_fail(at, "Step value cannot be zero");
}
)C"},
    {"c2s_places", "", "", "static int c2s_places = 7;\n"},
    {"c2s_grid_places", "", "", "static int c2s_grid_places = 6;\n"},
    {"c2s_line_has_text", "", "", "static int c2s_line_has_text = 0;\n"},
    {"c2s_fixed", "c2s_spell", "stdio", R"C(static void c2s_fixed(char *out, double v, int places) {
    if (v < 1e15 && v > -1e15) sprintf(out, "%.*f", places, v);
    else c2s_spell(out, v);
}
)C"},
    {"c2s_print_int", "c2s_line_has_text", "stdio", R"C(static void c2s_print_int(int v) {
    printf("%d ", v);
    c2s_line_has_text = 1;
}
)C"},
    {"c2s_print_real", "c2s_line_has_text c2s_fixed c2s_places", "stdio", R"C(static void c2s_print_real(double v) {
    char number[400];
    c2s_fixed(number, v, c2s_places);
    printf("%s ", number);
    c2s_line_has_text = 1;
}
)C"},
    {"c2s_print_char", "c2s_line_has_text", "stdio", R"C(static void c2s_print_char(char c) {
    if (c == 0) printf(" ");
    else printf("%c ", c);
    c2s_line_has_text = 1;
}
)C"},
    {"c2s_print_string", "c2s_line_has_text", "stdio", R"C(static void c2s_print_string(const char *s) {
    printf("%s ", s);
    c2s_line_has_text = 1;
}
)C"},
    {"c2s_print_text", "c2s_line_has_text", "stdio", R"C(static void c2s_print_text(const char *s, int room) {
    int i;
    for (i = 0; i < room && s[i] != 0; ++i) putchar(s[i]);
    putchar(' ');
    c2s_line_has_text = 1;
}
)C"},
    {"c2s_print_ints", "c2s_line_has_text", "stdio", R"C(static void c2s_print_ints(const int *a, int rows, int columns) {
    char number[16];
    int i, width = 0;
    for (i = 0; i < rows * columns; ++i) {
        const int n = sprintf(number, "%d", a[i]);
        if (n > width) width = n;
    }
    if (rows > 1 && c2s_line_has_text) printf("\n");
    for (i = 0; i < rows * columns; ++i) printf("%s%*d", i == 0 ? "" : i % columns == 0 ? "\n" : "  ", width, a[i]);
    printf(" ");
    c2s_line_has_text = 1;
}
)C"},
    {"c2s_print_reals", "c2s_line_has_text c2s_fixed c2s_grid_places", "stdio string", R"C(static void c2s_print_reals(const double *a, int rows, int columns) {
    char number[400];
    int i, width = 0;
    for (i = 0; i < rows * columns; ++i) {
        c2s_fixed(number, a[i], c2s_grid_places);
        if ((int)strlen(number) > width) width = (int)strlen(number);
    }
    if (rows > 1 && c2s_line_has_text) printf("\n");
    for (i = 0; i < rows * columns; ++i) {
        c2s_fixed(number, a[i], c2s_grid_places);
        printf("%s%*s", i == 0 ? "" : i % columns == 0 ? "\n" : "  ", width, number);
    }
    printf(" ");
    c2s_line_has_text = 1;
}
)C"},
    {"c2s_print_chars", "c2s_line_has_text", "stdio", R"C(static void c2s_print_chars(const char *a, int rows, int columns) {
    int i, width = 0;
    for (i = 0; i < rows * columns; ++i) if (a[i] != 0) width = 1;
    if (rows > 1 && c2s_line_has_text) printf("\n");
    for (i = 0; i < rows * columns; ++i) {
        printf("%s", i == 0 ? "" : i % columns == 0 ? "\n" : "  ");
        if (width > 0) putchar(a[i] != 0 ? a[i] : ' ');
    }
    printf(" ");
    c2s_line_has_text = 1;
}
)C"},
    {"c2s_line_end", "c2s_line_has_text", "stdio", R"C(static void c2s_line_end(void) {
    putchar('\n');
    c2s_line_has_text = 0;
}
)C"},
    {"c2s_print_places", "c2s_places c2s_grid_places", "", R"C(static void c2s_print_places(int places) {
    if (places > 24) places = 24;
    c2s_places = places < 0 ? 7 : places;
    c2s_grid_places = places < 0 ? 6 : places;
}
)C"},
    {"c2s_keep", "", "stdio stdlib", R"C(/* Texts made for one statement: c2s_let_go gives back those made since the mark. */
struct c2s_kept { struct c2s_kept *before; char text[1]; };
static struct c2s_kept *c2s_last = 0;
static char *c2s_keep(size_t length) {
    struct c2s_kept *kept = (struct c2s_kept *)malloc(sizeof *kept + length);
    if (kept == 0) { printf("Out of memory\n"); exit(1); }
    kept->before = c2s_last;
    kept->text[length] = 0;
    c2s_last = kept;
    return kept->text;
}
static void c2s_let_go(struct c2s_kept *mark) {
    while (c2s_last != mark) {
        struct c2s_kept *before = c2s_last->before;
        free(c2s_last);
        c2s_last = before;
    }
}
)C"},
    {"c2s_join", "c2s_keep", "string", R"C(static char *c2s_join(const char *a, const char *b) {
    const size_t length = strlen(a);
    char *joined = c2s_keep(length + strlen(b));
    memcpy(joined, a, length);
    strcpy(joined + length, b);
    return joined;
}
)C"},
    {"c2s_letter", "c2s_keep", "", R"C(static char *c2s_letter(char c) {
    char *letter = c2s_keep(1);
    letter[0] = c;
    return letter;
}
)C"},
    {"c2s_text", "c2s_keep", "string", R"C(/* A text that fills its array has no end mark, and is copied to be given one. */
static const char *c2s_text(const char *s, int room) {
    if (memchr(s, 0, (size_t)room) != 0) return s;
    return (const char *)memcpy(c2s_keep((size_t)room), s, (size_t)room);
}
)C"},
    {"c2s_set_text", "", "string", R"C(static void c2s_set_text(char *to, int room, const char *from) {
    int length = (int)strlen(from);
    if (length > room - 1) length = room - 1;
    memmove(to, from, (size_t)length);
    memset(to + length, 0, (size_t)(room - length));
}
)C"},
    {"c2s_append", "c2s_set_text", "string", R"C(static void c2s_append(char *to, int room, const char *more) {
    const int length = (int)strlen(to);
    c2s_set_text(to + length, room - length, more);
}
)C"},
    {"c2s_copy_chars", "", "string", R"C(static void c2s_copy_chars(char *to, int rows, int room, const char *from, int from_rows, int from_room) {
    const int n = room - 1 < from_room ? room - 1 : from_room;
    int i;
    for (i = 0; i < rows; ++i, to += room, from += from_room) {
        if (i < from_rows) memmove(to, from, (size_t)n);
        memset(to + (i < from_rows ? n : 0), 0, (size_t)(room - (i < from_rows ? n : 0)));
    }
}
)C"},
    {"c2s_copy_ints", "", "", R"C(static void c2s_copy_ints(int *to, int rows, int columns, const int *from, int from_rows, int from_columns) {
    int i, j;
    for (i = 0; i < rows; ++i)
        for (j = 0; j < columns; ++j)
            to[i * columns + j] = i < from_rows && j < from_columns ? from[i * from_columns + j] : 0;
}
)C"},
    {"c2s_copy_reals", "", "", R"C(static void c2s_copy_reals(double *to, int rows, int columns, const double *from, int from_rows, int from_columns) {
    int i, j;
    for (i = 0; i < rows; ++i)
        for (j = 0; j < columns; ++j)
            to[i * columns + j] = i < from_rows && j < from_columns ? from[i * from_columns + j] : 0.0;
}
)C"},
    {"c2s_expect", "c2s_fail", "stdio", R"C(static void c2s_expect(int there, int given, int axis, const char *at) {
    char why[96];
    if (there == given) return;
    sprintf(why, "A list with %d in dimension %d does not fill an array with %d", given, axis, there);
    c2s_fail(at, why);
}
)C"},
    {"c2s_match", "c2s_fail", "stdio", R"C(static void c2s_match(int there, int given, const char *at) {
    char why[80];
    if (there == given) return;
    sprintf(why, "An array of %d does not match one of %d", given, there);
    c2s_fail(at, why);
}
)C"},
    {"c2s_in_range", "c2s_fail", "stdio", R"C(static int c2s_in_range(const char *name, double v, const char *at) {
    char why[400];
    if (v >= -2147483648.0 && v <= 2147483647.0) return (int)v;
    sprintf(why, "%s: %.0f is past int's range", name, v);
    c2s_fail(at, why);
    return 0;
}
)C"},
    {"c2s_whole", "c2s_in_range", "ctype", R"C(static int c2s_whole(const char *name, const char *text, const char *at) {
    double v = 0;
    int isNegative;
    while (isspace((unsigned char)*text)) ++text;
    isNegative = *text == '-';
    if (*text == '-' || *text == '+') ++text;
    while (isdigit((unsigned char)*text)) v = v * 10 + (*text++ - '0');
    return c2s_in_range(name, isNegative ? -v : v, at);
}
)C"},
    {"c2s_done", "c2s_fail", "stdio string errno", R"C(static int c2s_done(const char *name, int isDone, int answer, const char *at) {
    char why[160];
    if (isDone) return answer;
    sprintf(why, "%s: %.120s", name, errno != 0 ? strerror(errno) : "failed");
    c2s_fail(at, why);
    return answer;
}
)C"},
    {"c2s_files", "", "stdio", R"C(static FILE *c2s_files[16];
static FILE *c2s_file(int file) { return file >= 0 && file < 16 ? c2s_files[file] : 0; }
)C"},
    {"c2s_open", "c2s_files", "stdio", R"C(static int c2s_open(const char *name, const char *how) {
    int file = 0;
    while (file < 16 && c2s_files[file] != 0) ++file;
    if (file == 16 || name[0] == 0) return -1;
    c2s_files[file] = fopen(name, how);
    return c2s_files[file] != 0 ? file : -1;
}
)C"},
    {"c2s_read", "c2s_files", "stdio", R"C(static int c2s_read(int file) {
    const int c = c2s_file(file) != 0 ? fgetc(c2s_file(file)) : EOF;
    return c == EOF ? -1 : c;
}
)C"},
    {"c2s_write", "c2s_files", "stdio", R"C(static int c2s_write(int file, int c) {
    if (c2s_file(file) == 0 || fputc(c & 255, c2s_file(file)) == EOF) return -1;
    return c & 255;
}
)C"},
    {"c2s_close", "c2s_files", "stdio", R"C(static int c2s_close(int file) {
    FILE *closed = c2s_file(file);
    if (closed == 0) return -1;
    c2s_files[file] = 0;
    return fclose(closed) == 0 ? 0 : -1;
}
)C"},
    {"c2s_read_rows", "c2s_read c2s_fail", "string", R"C(/* A line is a row: one longer than its row stops the program, since a row of C cannot grow. */
static void c2s_read_rows(int file, char *page, int rows, int room, const char *at) {
    int row = 0, n = 0, c = 0;
    memset(page, 0, (size_t)rows * (size_t)room);
    while (row < rows && (c = c2s_read(file)) >= 0) {
        if (c == '\n') { ++row; n = 0; }
        else if (c != '\r') {
            if (n >= room - 1) c2s_fail(at, "readall: a line is longer than its row");
            page[row * room + n++] = (char)c;
        }
    }
}
)C"},
    {"c2s_write_rows", "c2s_write", "", R"C(static int c2s_write_rows(int file, const char *page, int rows, int room) {
    int i, j;
    for (i = 0; i < rows; ++i) {
        for (j = 0; j < room && page[i * room + j] != 0; ++j)
            if (c2s_write(file, (unsigned char)page[i * room + j]) < 0) return -1;
        if (c2s_write(file, '\n') < 0) return -1;
    }
    return rows;
}
)C"},
};

std::set<std::string> words(const char *text) {
    std::set<std::string> found;
    std::istringstream in(text);
    for (std::string word; in >> word;) found.insert(word);
    return found;
}

}

std::string helperCode(std::set<std::string> asked, std::set<std::string> &includes) {
    const int count = static_cast<int>(sizeof kHelpers / sizeof kHelpers[0]);
    for (int i = count; i-- > 0;) {
        if (!asked.count(kHelpers[i].name)) continue;
        const std::set<std::string> needs = words(kHelpers[i].needs);
        asked.insert(needs.begin(), needs.end());
    }
    std::string code;
    for (const Helper &helper : kHelpers) {
        if (!asked.count(helper.name)) continue;
        const std::set<std::string> named = words(helper.includes);
        includes.insert(named.begin(), named.end());
        code += helper.code;
    }
    return code;
}

}
