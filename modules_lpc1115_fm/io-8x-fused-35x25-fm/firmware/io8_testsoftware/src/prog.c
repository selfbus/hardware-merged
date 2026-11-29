/*
 * Prog button / Prog LED test.
 *
 * GPIO2 is shared (classic Selfbus wiring):
 *   LED on  : GPIO2 driven low  (LED1 + R16 1k to +3V3)
 *   LED off : GPIO2 input with pull-up
 *   Button  : pulls GPIO2 to GND (also lights the LED in hardware)
 * To read the button while the LED is on, the pin is briefly switched to
 * input (a few microseconds - invisible for the LED).
 */
#include "tests.h"
#include "board.h"
#include "term.h"
#include "pico/stdlib.h"

static bool led_on;

void prog_init(void)
{
    gpio_init(PIN_PROG);
    gpio_put(PIN_PROG, 0);
    gpio_set_dir(PIN_PROG, GPIO_IN);
    gpio_pull_up(PIN_PROG);
    led_on = false;
}

void prog_led(bool on)
{
    led_on = on;
    if (on) {
        gpio_put(PIN_PROG, 0);
        gpio_set_dir(PIN_PROG, GPIO_OUT);
    } else {
        gpio_set_dir(PIN_PROG, GPIO_IN);
    }
}

bool prog_led_state(void)
{
    return led_on;
}

bool prog_button_pressed(void)
{
    if (!led_on)
        return !gpio_get(PIN_PROG);

    gpio_set_dir(PIN_PROG, GPIO_IN);
    busy_wait_us(20);
    bool pressed = !gpio_get(PIN_PROG);
    gpio_set_dir(PIN_PROG, GPIO_OUT);
    return pressed;
}

void test_prog(void)
{
    printf("\n--- Prog button / Prog LED test (GPIO2, JP8) ---\n");
    printf("Press the Prog button: every press toggles the Prog LED.\n");
    printf("Note: while the button is held, the LED is lit by hardware.\n");
    printf("Keys: l = toggle LED manually, q/ESC = exit\n\n");

    prog_led(false);
    bool stable = prog_button_pressed();
    bool last_raw = stable;
    int  same_cnt = 0;
    uint32_t presses = 0, releases = 0;
    bool redraw = true;

    if (stable)
        printf("WARNING: button reads 'pressed' at start - pin stuck low?\n");

    for (;;) {
        int c = term_getc_nb();
        if (c >= 0) {
            if (term_exit_key(c))
                break;
            if (c == 'l' || c == 'L') {
                prog_led(!led_on);
                redraw = true;
            }
        }

        // Debounce: 5 ms sampling, 4 equal samples
        bool raw = prog_button_pressed();
        if (raw == last_raw) {
            if (same_cnt < 4)
                same_cnt++;
        } else {
            same_cnt = 0;
            last_raw = raw;
        }
        if (same_cnt == 4 && raw != stable) {
            stable = raw;
            if (stable) {
                presses++;
                prog_led(!led_on);
            } else {
                releases++;
            }
            redraw = true;
        }

        if (redraw) {
            printf("\rButton: %-8s  LED: %-3s  presses: %lu  releases: %lu" CLR_EOL,
                   stable ? "PRESSED" : "released", led_on ? "ON" : "off",
                   (unsigned long)presses, (unsigned long)releases);
            redraw = false;
        }
        sleep_ms(5);
    }

    prog_led(false);
    printf("\n\nProg test finished: %lu presses detected. ", (unsigned long)presses);
    term_result(presses > 0);
    printf("\n");
}
