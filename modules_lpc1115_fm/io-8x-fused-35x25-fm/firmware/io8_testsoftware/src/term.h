/*
 * Small terminal helpers on top of pico stdio (UART0 / JP7).
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define KEY_ESC     0x1B
#define KEY_CTRL_C  0x03
#define KEY_CTRL_X  0x18

#define CLR_EOL     "\x1b[K"

// Raw non-blocking read (CR/LF included), -1 if nothing available
int  term_getc_raw_nb(void);
// Non-blocking key read, CR/LF are consumed; -1 if no key available
int  term_getc_nb(void);
// Blocking key read, CR/LF are consumed
int  term_getc(void);
// Returns true if q, Q, ESC or Ctrl-C was pressed (non-blocking)
bool term_exit_key(int c);
bool term_check_abort(void);
// Discard pending input
void term_flush_input(void);
// Line input with echo/backspace. Returns length, or -1 if aborted with ESC.
int  term_readline(char *buf, int maxlen);
// Asks a yes/no question, returns true on 'y'
bool term_confirm(const char *question);
// Reads a number (decimal or 0x.. hex). Returns false on abort/empty/invalid.
bool term_read_number(const char *prompt, long *value);
// Prints PASS/FAIL tag
void term_result(bool ok);
