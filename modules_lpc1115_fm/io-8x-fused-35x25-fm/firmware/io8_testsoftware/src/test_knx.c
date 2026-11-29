/*
 * KNX transceiver connector test, JP3 "EIB":
 *   pin 1 = EIB_OUT (GPIO24)  - transmit, default active high
 *   pin 2 = BUS_V   (GPIO29 / ADC3) - bus voltage (divided by transceiver)
 *   pin 3 = EIB_IN  (GPIO25)  - receive
 *
 * Monitor: BUS_V, EIB_IN level, edge counter, pulse widths and bursts
 * (a KNX "0" bit is a ~35 us pulse within a 104 us bit time; telegrams are
 * separated by >= 50 bit times).
 * Transmit test: sends short 35 us pulses on EIB_OUT and counts the echo on
 * EIB_IN (needs transceiver + powered bus).
 */
#include "tests.h"
#include "board.h"
#include "term.h"
#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "hardware/sync.h"

#define BURST_GAP_US   3000

static volatile uint32_t edges_fall, edges_rise, bursts;
static volatile uint32_t last_edge_us, last_fall_us, last_rise_us;
static volatile uint32_t low_min, low_max, high_min, high_max;
static bool  out_active_high = true;
static float bus_v_factor = 1.0f;

static void eib_in_irq(uint gpio, uint32_t events)
{
    if (gpio != PIN_EIB_IN)
        return;
    uint32_t now = time_us_32();
    if (now - last_edge_us > BURST_GAP_US)
        bursts++;
    last_edge_us = now;

    if (events & GPIO_IRQ_EDGE_FALL) {
        edges_fall++;
        uint32_t w = now - last_rise_us;     // high phase just ended
        if (w < 1000) {
            if (w < high_min) high_min = w;
            if (w > high_max) high_max = w;
        }
        last_fall_us = now;
    }
    if (events & GPIO_IRQ_EDGE_RISE) {
        edges_rise++;
        uint32_t w = now - last_fall_us;     // low phase just ended
        if (w < 1000) {
            if (w < low_min) low_min = w;
            if (w > low_max) low_max = w;
        }
        last_rise_us = now;
    }
}

static void knx_reset_stats(void)
{
    uint32_t s = save_and_disable_interrupts();
    edges_fall = edges_rise = bursts = 0;
    low_min = high_min = UINT32_MAX;
    low_max = high_max = 0;
    last_edge_us = last_fall_us = last_rise_us = time_us_32();
    restore_interrupts(s);
}

static void eib_out_set(bool active)
{
    gpio_put(PIN_EIB_OUT, active == out_active_high);
}

void knx_init(void)
{
    gpio_init(PIN_EIB_OUT);
    eib_out_set(false);
    gpio_set_dir(PIN_EIB_OUT, GPIO_OUT);

    gpio_init(PIN_EIB_IN);
    gpio_set_dir(PIN_EIB_IN, GPIO_IN);
    gpio_pull_up(PIN_EIB_IN);

    adc_init();
    adc_gpio_init(PIN_BUS_V);
}

float knx_bus_v_pin(void)
{
    adc_select_input(BUS_V_ADC_INPUT);
    uint32_t sum = 0;
    for (int i = 0; i < 16; i++)
        sum += adc_read();
    return adc_raw_to_volts(sum / 16.0f);
}

static void knx_irq_enable(bool on)
{
    if (on) {
        knx_reset_stats();
        gpio_set_irq_enabled_with_callback(PIN_EIB_IN, GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE,
                                           true, eib_in_irq);
    } else {
        gpio_set_irq_enabled(PIN_EIB_IN, GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE, false);
    }
}

static void print_range(const char *name, uint32_t mn, uint32_t mx)
{
    if (mn == UINT32_MAX)
        printf("%s: --", name);
    else
        printf("%s: %lu..%lu us", name, (unsigned long)mn, (unsigned long)mx);
}

static void knx_monitor(void)
{
    printf("\nMonitor (q/ESC = exit, c = clear counters). BUS_V scale factor: %.2f\n",
           bus_v_factor);
    knx_irq_enable(true);
    absolute_time_t next = get_absolute_time();
    for (;;) {
        int c = term_getc_nb();
        if (c >= 0) {
            if (term_exit_key(c)) break;
            if (c == 'c' || c == 'C') knx_reset_stats();
        }
        if (time_reached(next)) {
            float v = knx_bus_v_pin();
            printf("\rBUS_V %.3f V (x%.1f = %.2f V) | EIB_IN=%d | edges F/R %lu/%lu | bursts %lu | ",
                   v, bus_v_factor, v * bus_v_factor, gpio_get(PIN_EIB_IN),
                   (unsigned long)edges_fall, (unsigned long)edges_rise, (unsigned long)bursts);
            print_range("low", low_min, low_max);
            printf(" | ");
            print_range("high", high_min, high_max);
            printf(CLR_EOL);
            next = make_timeout_time_ms(250);
        }
        sleep_ms(1);
    }
    knx_irq_enable(false);
    printf("\n");
}

static void knx_transmit_test(void)
{
    const int pulses = 8;
    printf("\nThis sends %d pulses of 35 us (bit time 104 us) on EIB_OUT (%s).\n",
           pulses, out_active_high ? "active high" : "active low");
    printf("On a live KNX bus this is a short, invalid frame (other devices ignore it).\n");
    if (!term_confirm("Send now?"))
        return;

    knx_irq_enable(true);
    // wait for an idle bus: no edges for 10 ms (max. 1 s)
    absolute_time_t give_up = make_timeout_time_ms(1000);
    while (time_us_32() - last_edge_us < 10000) {
        if (time_reached(give_up)) {
            printf("Bus not idle (EIB_IN keeps toggling) - aborted.\n");
            knx_irq_enable(false);
            return;
        }
        sleep_ms(1);
    }
    knx_reset_stats();

    absolute_time_t t = make_timeout_time_us(100);
    for (int i = 0; i < pulses; i++) {
        busy_wait_until(t);
        eib_out_set(true);
        busy_wait_until(delayed_by_us(t, 35));
        eib_out_set(false);
        t = delayed_by_us(t, 104);
    }
    sleep_ms(5);
    knx_irq_enable(false);

    uint32_t f = edges_fall, r = edges_rise;
    printf("Echo on EIB_IN: %lu falling / %lu rising edges (expected %d each). ",
           (unsigned long)f, (unsigned long)r, pulses);
    print_range("low", low_min, low_max);
    printf("\n");
    bool ok = (f == (uint32_t)pulses && r == (uint32_t)pulses);
    printf("KNX transmit/receive loop: ");
    term_result(ok);
    printf("\n");
    if (f == 0 && r == 0)
        printf("  No echo: transceiver connected? bus powered? EIB_OUT polarity (i)?\n");
}

void test_knx(void)
{
    printf("\n--- KNX test (JP3 \"EIB\": 1 = EIB_OUT/GPIO24, 2 = BUS_V/GPIO29-ADC3, 3 = EIB_IN/GPIO25) ---\n");
    knx_init();

    for (;;) {
        printf("\nBUS_V pin: %.3f V   EIB_IN: %d   EIB_OUT: %s\n", knx_bus_v_pin(),
               gpio_get(PIN_EIB_IN), out_active_high ? "active high" : "active low");
        printf("Keys: m = monitor, t = transmit test, i = invert EIB_OUT polarity,\n");
        printf("      f = set BUS_V scale factor (now %.2f), q/ESC = exit\nknx> ", bus_v_factor);
        int c = term_getc();
        printf("%c\n", (c >= 0x20 && c < 0x7F) ? c : ' ');
        if (term_exit_key(c))
            break;
        switch (c) {
        case 'm': case 'M':
            knx_monitor();
            break;
        case 't': case 'T':
            knx_transmit_test();
            break;
        case 'i': case 'I':
            out_active_high = !out_active_high;
            eib_out_set(false);
            printf("EIB_OUT is now %s (idle level %d).\n",
                   out_active_high ? "active high" : "active low", gpio_get(PIN_EIB_OUT));
            break;
        case 'f': case 'F': {
            char b[16];
            printf("Factor BUS_V(real) / BUS_V(pin), e.g. 11.0: ");
            if (term_readline(b, sizeof b) > 0) {
                float v = 0;
                if (sscanf(b, "%f", &v) == 1 && v > 0.0f && v < 1000.0f)
                    bus_v_factor = v;
            }
            printf("Factor: %.2f\n", bus_v_factor);
            break;
        }
        default:
            break;
        }
    }
    eib_out_set(false);
}
