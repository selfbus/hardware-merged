/*
 * Debug UART test: UART1 on JP6 "DBG" (pin 1 = TXD/GPIO4, pin 2 = RXD/GPIO5).
 *   - loopback test at several baud rates (bridge JP6 pin 1 <-> pin 2)
 *   - transmit test string (check with an external USB-UART adapter)
 *   - bridge mode: terminal <-> JP6 (exit with 3x ESC or Ctrl-X)
 */
#include <string.h>
#include "tests.h"
#include "board.h"
#include "term.h"
#include "pico/stdlib.h"
#include "hardware/uart.h"

#define DBG_UART uart1

static uint32_t dbg_baud = 115200;

static void dbg_uart_init(uint32_t baud)
{
    uart_init(DBG_UART, baud);
    uart_set_format(DBG_UART, 8, 1, UART_PARITY_NONE);
    uart_set_fifo_enabled(DBG_UART, true);
    gpio_set_function(PIN_DBG_TXD, GPIO_FUNC_UART);
    gpio_set_function(PIN_DBG_RXD, GPIO_FUNC_UART);
    gpio_pull_up(PIN_DBG_RXD);
}

static void dbg_uart_deinit(void)
{
    uart_deinit(DBG_UART);
    gpio_init(PIN_DBG_TXD);
    gpio_init(PIN_DBG_RXD);
    gpio_set_dir(PIN_DBG_TXD, GPIO_IN);
    gpio_set_dir(PIN_DBG_RXD, GPIO_IN);
    gpio_pull_up(PIN_DBG_TXD);
    gpio_pull_up(PIN_DBG_RXD);
}

static void dbg_uart_drain(void)
{
    sleep_ms(2);
    while (uart_is_readable(DBG_UART))
        (void)uart_get_hw(DBG_UART)->dr;
}

// Sends len bytes and collects the echo. Returns number of bad bytes.
static int loopback_run(uint32_t baud, bool verbose)
{
    enum { N = 128 };
    uint8_t tx[N], rx[N];
    int rx_n = 0, line_err = 0;

    uint32_t actual = uart_init(DBG_UART, baud);
    uart_set_format(DBG_UART, 8, 1, UART_PARITY_NONE);
    dbg_uart_drain();

    for (int i = 0; i < N; i++)
        tx[i] = (uint8_t)(i == 0 ? 0x00 : i == 1 ? 0xFF : (i * 37 + 11));

    // byte time in us (10 bits) + generous margin
    uint32_t byte_us = 10u * 1000000u / baud + 1;
    for (int i = 0; i < N; i++) {
        uart_putc_raw(DBG_UART, tx[i]);
        while (uart_is_readable(DBG_UART) && rx_n < N) {
            uint32_t dr = uart_get_hw(DBG_UART)->dr;
            if (dr & 0xF00) line_err++;
            rx[rx_n++] = (uint8_t)dr;
        }
    }
    absolute_time_t to = make_timeout_time_us(byte_us * 40 + 5000);
    while (rx_n < N && !time_reached(to)) {
        if (uart_is_readable(DBG_UART)) {
            uint32_t dr = uart_get_hw(DBG_UART)->dr;
            if (dr & 0xF00) line_err++;
            rx[rx_n++] = (uint8_t)dr;
        }
    }

    int bad = N - rx_n;
    for (int i = 0; i < rx_n; i++)
        if (rx[i] != tx[i]) bad++;
    bad += line_err;

    if (verbose) {
        printf("  %7lu baud (actual %7lu): sent %d, received %d, errors %d ",
               (unsigned long)baud, (unsigned long)actual, N, rx_n, bad);
        term_result(bad == 0);
        printf("\n");
    }
    return bad;
}

bool uart_loopback_test(bool verbose)
{
    static const uint32_t bauds[] = { 9600, 19200, 57600, 115200, 460800, 921600 };
    dbg_uart_init(dbg_baud);
    int fails = 0;
    for (unsigned i = 0; i < sizeof bauds / sizeof bauds[0]; i++)
        if (loopback_run(bauds[i], verbose) != 0)
            fails++;
    dbg_uart_deinit();
    return fails == 0;
}

static void uart_bridge(void)
{
    dbg_uart_init(dbg_baud);
    dbg_uart_drain();
    printf("\nBridge mode: terminal <-> JP6 at %lu baud 8N1.\n", (unsigned long)dbg_baud);
    printf("Leave the bridge: press ESC 3 times within 1 s (or Ctrl-X).\n\n");

    uint32_t to_jp6 = 0, from_jp6 = 0;
    int esc_cnt = 0;
    absolute_time_t esc_first = get_absolute_time();
    for (;;) {
        int c = term_getc_raw_nb();
        if (c == KEY_CTRL_X)
            break;
        if (c == KEY_ESC) {
            if (esc_cnt == 0 || absolute_time_diff_us(esc_first, get_absolute_time()) > 1000000) {
                esc_cnt = 0;
                esc_first = get_absolute_time();
            }
            if (++esc_cnt >= 3)
                break;
        } else if (c >= 0) {
            esc_cnt = 0;
        }
        if (c >= 0) {
            uart_putc_raw(DBG_UART, (char)c);
            to_jp6++;
        }
        while (uart_is_readable(DBG_UART)) {
            putchar_raw(uart_getc(DBG_UART));
            from_jp6++;
        }
        tight_loop_contents();
    }
    printf("\n\nBridge closed: %lu bytes sent, %lu bytes received.\n",
           (unsigned long)to_jp6, (unsigned long)from_jp6);
    dbg_uart_deinit();
}

static void uart_send_test_string(void)
{
    dbg_uart_init(dbg_baud);
    const char *s = "Selfbus IO8 test: UART1/JP6 TXD 0123456789 ABCDEFGHIJKLMNOPQRSTUVWXYZ\r\n";
    for (int i = 0; i < 5; i++)
        uart_puts(DBG_UART, s);
    uart_tx_wait_blocking(DBG_UART);
    printf("Test string sent 5x on JP6 pin 1 (TXD) at %lu baud 8N1.\n", (unsigned long)dbg_baud);
    dbg_uart_deinit();
}

static void uart_pin_levels(void)
{
    dbg_uart_deinit();   // both pins input with pull-up
    sleep_us(100);
    printf("Pin levels (input, pull-up): JP6.1 TXD=%d  JP6.2 RXD=%d\n",
           gpio_get(PIN_DBG_TXD), gpio_get(PIN_DBG_RXD));
    printf("  (an idle UART line is high; 0 = pulled low externally / short)\n");
}

void test_uart(void)
{
    printf("\n--- UART test (UART1 on JP6 \"DBG\": pin 1 = TXD/GPIO4, pin 2 = RXD/GPIO5) ---\n");
    printf("KNX connector JP3 is tested in menu item 6 (KNX test).\n");

    for (;;) {
        printf("\nKeys: l = loopback test (bridge JP6 pin 1 <-> 2), t = send test string,\n");
        printf("      b = bridge mode, s = set baud (now %lu), p = pin levels, q/ESC = exit\nuart> ",
               (unsigned long)dbg_baud);
        int c = term_getc();
        printf("%c\n", (c >= 0x20 && c < 0x7F) ? c : ' ');
        if (term_exit_key(c))
            break;
        switch (c) {
        case 'l': case 'L': {
            printf("Loopback test:\n");
            bool ok = uart_loopback_test(true);
            printf("UART loopback: ");
            term_result(ok);
            printf("\n");
            break;
        }
        case 't': case 'T':
            uart_send_test_string();
            break;
        case 'b': case 'B':
            uart_bridge();
            break;
        case 's': case 'S': {
            long b;
            if (term_read_number("Baud rate (300..3000000): ", &b) && b >= 300 && b <= 3000000)
                dbg_baud = (uint32_t)b;
            printf("Baud rate: %lu\n", (unsigned long)dbg_baud);
            break;
        }
        case 'p': case 'P':
            uart_pin_levels();
            break;
        default:
            break;
        }
    }
    dbg_uart_deinit();
}
