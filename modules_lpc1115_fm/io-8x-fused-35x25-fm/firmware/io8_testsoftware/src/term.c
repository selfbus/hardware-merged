#include "term.h"
#include <stdlib.h>
#include <ctype.h>
#include "pico/stdlib.h"

int term_getc_raw_nb(void)
{
    int c = getchar_timeout_us(0);
    return (c < 0) ? -1 : c;
}

static int term_getc_raw(void)
{
    int c;
    do {
        c = getchar_timeout_us(100000);
    } while (c < 0);
    return c;
}

// Key input for menus: CR and LF are consumed silently
int term_getc_nb(void)
{
    int c;
    do {
        c = term_getc_raw_nb();
    } while (c == '\r' || c == '\n');
    return c;
}

int term_getc(void)
{
    int c;
    do {
        c = term_getc_raw();
    } while (c == '\r' || c == '\n');
    return c;
}

bool term_exit_key(int c)
{
    return c == 'q' || c == 'Q' || c == KEY_ESC || c == KEY_CTRL_C;
}

bool term_check_abort(void)
{
    int c = term_getc_nb();
    return c >= 0 && term_exit_key(c);
}

void term_flush_input(void)
{
    while (getchar_timeout_us(1000) >= 0) { }
}

int term_readline(char *buf, int maxlen)
{
    int n = 0;
    bool first = true;
    for (;;) {
        int c = term_getc_raw();
        // LF directly after the CR of a previous line (CR/LF terminal): skip
        if (first && c == '\n') {
            first = false;
            continue;
        }
        first = false;
        if (c == '\r' || c == '\n') {
            printf("\n");
            buf[n] = 0;
            // a trailing LF of a CR/LF pair is dropped by the next
            // term_getc*() / term_readline() call
            return n;
        }
        if (c == KEY_ESC || c == KEY_CTRL_C) {
            printf(" [cancelled]\n");
            buf[0] = 0;
            return -1;
        }
        if (c == 0x08 || c == 0x7F) {
            if (n > 0) {
                n--;
                printf("\b \b");
            }
            continue;
        }
        if (isprint(c) && n < maxlen - 1) {
            buf[n++] = (char)c;
            putchar(c);
        }
    }
}

bool term_confirm(const char *question)
{
    printf("%s [y/N] ", question);
    int c = term_getc();
    bool yes = (c == 'y' || c == 'Y');
    printf("%s\n", yes ? "yes" : "no");
    return yes;
}

bool term_read_number(const char *prompt, long *value)
{
    char buf[24];
    printf("%s", prompt);
    if (term_readline(buf, sizeof buf) <= 0)
        return false;
    char *end;
    long v = strtol(buf, &end, 0);
    if (*end != 0) {
        printf("Invalid number: %s\n", buf);
        return false;
    }
    *value = v;
    return true;
}

void term_result(bool ok)
{
    printf(ok ? "[PASS]" : "[FAIL]");
}
