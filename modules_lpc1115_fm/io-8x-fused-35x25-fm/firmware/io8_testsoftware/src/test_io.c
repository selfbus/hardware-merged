/*
 * IO input / output test (connector X3, IN1..IN8).
 *
 * Every channel: GPIO -> series R -> protection -> X3; the input circuit
 * differs between board V1.9-RP2354 (RP2350 A2) and V2.0, see board.h. On-board pull
 * resistors define the open level, so the internal pulls are disabled.
 *   Input : '1' = voltage applied to INx, '0' = INx open / low
 *   Output: '1' = GPIO drives high -> INx sources current (e.g. LED to GND)
 */
#include "tests.h"
#include "board.h"
#include "term.h"
#include "pico/stdlib.h"
#include "hardware/adc.h"

const io_channel_t io_ch[IO_CHANNELS] = {
    { 27, "IO1",  3, 1 },
    { 28, "IO2",  4, 2 },
    { 26, "IO3",  5, 0 },
    { 22, "IO4",  6, -1 },
    { 21, "IO5",  7, -1 },
    {  6, "IO7",  8, -1 },   // IN6  (crossed in schematic)
    { 20, "IO6",  9, -1 },   // IN7  (crossed in schematic)
    { 11, "IO8", 10, -1 },
};

static void print_channel_table(void)
{
    printf("  Channel  X3-pin  GPIO  Net   ADC\n");
    for (int i = 0; i < IO_CHANNELS; i++) {
        printf("  IN%d      X3.%-2d   %2d    %-4s  ", i + 1, io_ch[i].x3_pin,
               io_ch[i].gpio, io_ch[i].net);
        if (io_ch[i].adc >= 0)
            printf("ADC%d\n", io_ch[i].adc);
        else
            printf("-\n");
    }
}

void io_init_inputs(void)
{
    for (int i = 0; i < IO_CHANNELS; i++) {
        uint g = io_ch[i].gpio;
        gpio_init(g);
        gpio_set_dir(g, GPIO_IN);
        gpio_disable_pulls(g);
    }
}

uint8_t io_read_all(void)
{
    uint8_t v = 0;
    for (int i = 0; i < IO_CHANNELS; i++)
        if (gpio_get(io_ch[i].gpio))
            v |= 1u << i;
    return v;
}

// The digital input buffer is switched off while the ADC samples, so pad
// leakage (erratum RP2350-E9 on rev A2) cannot load the high-impedance node of
// V2.0 (100k pull-up, 100k x 1nF = 100 us, wait 10 tau). It is switched on
// again afterwards, so the digital test keeps working.
#define IO_ADC_SETTLE_US 1000

// V1.9-RP2354 divider: 1k + 100R in series, 8k2 to GND at the GPIO.
#define V1_R_SERIES   1100.0f
#define V1_R_PULLDOWN 8200.0f
// Above this GPIO voltage the 3V3 zener starts to clamp the node (V1.9-RP2354).
#define V1_PIN_CLAMP  3.15f

static float io_adc_pin_volts(int adc_input)
{
    uint g = 26u + (uint)adc_input;   // ADC0..3 = GPIO26..29
    gpio_set_input_enabled(g, false);
    sleep_us(IO_ADC_SETTLE_US);
    adc_select_input(adc_input);
    (void)adc_read();                 // discard first conversion after mux change
    uint32_t sum = 0;
    for (int i = 0; i < 8; i++)
        sum += adc_read();
    gpio_set_input_enabled(g, true);
    return adc_raw_to_volts(sum / 8.0f);
}

// Prints one ADC channel as "INx  1.23V".
//   V1.9-RP2354  : input voltage, back-calculated through the divider (linear while the
//         zener does not conduct; above that ">x.xV (y.yyV)", y = value
//         back-calculated anyway, valid if the zener is not fitted). The ADC
//         reference is ADC_AVDD = +3V3, so the pin can read at most ~3.3 V and
//         the input at most Vref * k (~3.74 V); at full scale only ">y.yyV".
//   V2.0: GPIO voltage. The BAT46W blocks for INx above ~3 V, so the reading
//         is ~3.3 V (pull-up) for open/high and about INx + Vf for low inputs.
static void io_print_adc(int ch, int adc_input)
{
    float v = io_adc_pin_volts(adc_input);
    if (board_is_v1()) {
        const float k = (V1_R_SERIES + V1_R_PULLDOWN) / V1_R_PULLDOWN;
        if (v >= g_adc_vref * (4090.0f / 4096.0f))      // ADC at full scale
            printf(" IN%d >%.2fV", ch, g_adc_vref * k);
        else if (v >= V1_PIN_CLAMP)
            printf(" IN%d >%.1fV (%.2fV)", ch, V1_PIN_CLAMP * k, v * k);
        else
            printf(" IN%d %5.2fV", ch, v * k);
    } else {
        printf(" IN%d %5.2fV", ch, v);
    }
}

static void print_bits(uint8_t v)
{
    for (int i = 0; i < IO_CHANNELS; i++)
        printf(" %c", (v & (1u << i)) ? '1' : '0');
}

void test_io_input(void)
{
    printf("\n--- IO input test (X3: IN1..IN8) ---\n");
    print_channel_table();
    printf("\n'1' = voltage on INx, '0' = INx open/low. Changes are logged.\n");
    if (board_is_v1())
        printf("Board V1.9-RP2354 (RP2350 A2): IN1..IN3 show the input voltage "
               "(divider 1k1/8k2 back-calculated).\n");
    else
        printf("Board V2.0: IN1..IN3 show the GPIO voltage (diode blocks above ~3 V,\n"
               "open/high reads ~3.3 V).\n");
    printf("Keys: q/ESC = exit\n\n");

    io_init_inputs();
    adc_init();   // ADC reads IN1..IN3 additionally (input buffer off only while sampling)

    uint8_t last = io_read_all();
    uint8_t seen_high = last, seen_low = (uint8_t)~last;
    uint32_t changes = 0;
    absolute_time_t next_draw = get_absolute_time();
    absolute_time_t t0 = get_absolute_time();

    printf("         IN 1 2 3 4 5 6 7 8\n");   // digits align with "  state:   " + bits
    for (;;) {
        if (term_check_abort())
            break;

        uint8_t now = io_read_all();
        uint8_t diff = now ^ last;
        if (diff) {
            float t = absolute_time_diff_us(t0, get_absolute_time()) / 1e6f;
            for (int i = 0; i < IO_CHANNELS; i++) {
                if (diff & (1u << i)) {
                    printf("\r" CLR_EOL "  %9.3f s  IN%d: %d -> %d\n", t, i + 1,
                           (last >> i) & 1, (now >> i) & 1);
                    changes++;
                }
            }
            seen_high |= now;
            seen_low  |= (uint8_t)~now;
            last = now;
            next_draw = get_absolute_time();
        }

        if (time_reached(next_draw)) {
            printf("\r  state:   ");
            print_bits(now);
            printf("  |");
            io_print_adc(1, 1);
            io_print_adc(2, 2);
            io_print_adc(3, 0);
            printf(" | changes: %lu" CLR_EOL, (unsigned long)changes);
            next_draw = make_timeout_time_ms(200);
        }
        sleep_ms(1);
    }

    printf("\n\nSummary (channel seen high AND low = toggled):\n  ");
    uint8_t toggled = seen_high & seen_low;
    for (int i = 0; i < IO_CHANNELS; i++)
        printf("IN%d:%s ", i + 1, (toggled & (1u << i)) ? "OK" : "--");
    printf("\n  All channels toggled: ");
    term_result(toggled == 0xFF);
    printf("\n");
}

static void io_set_outputs(uint8_t v)
{
    for (int i = 0; i < IO_CHANNELS; i++)
        gpio_put(io_ch[i].gpio, (v >> i) & 1);
}

void test_io_output(void)
{
    printf("\n--- IO output test (X3: IN1..IN8 as outputs) ---\n");
    print_channel_table();
    printf("\nOutput '1' drives the channel high (3.3 V via 150R + protection).\n");
    printf("Connect e.g. an LED (with series resistor) from X3.3..X3.10 to X3.1 (GND).\n");
    printf("Do NOT connect external voltage sources while this test runs!\n\n");
    printf("Keys: 1..8 = toggle channel, a = all on, n = all off,\n");
    printf("      r = running light on/off, b = blink all on/off, q/ESC = exit\n\n");

    for (int i = 0; i < IO_CHANNELS; i++) {
        uint g = io_ch[i].gpio;
        gpio_init(g);
        gpio_disable_pulls(g);
        gpio_set_drive_strength(g, GPIO_DRIVE_STRENGTH_8MA);
        gpio_put(g, 0);
        gpio_set_dir(g, GPIO_OUT);
    }

    uint8_t out = 0;
    enum { MODE_MANUAL, MODE_RUN, MODE_BLINK } mode = MODE_MANUAL;
    int run_pos = 0;
    absolute_time_t next_step = get_absolute_time();
    bool redraw = true;

    printf("          IN 1 2 3 4 5 6 7 8\n");  // digits align with "  output:   " + bits
    for (;;) {
        int c = term_getc_nb();
        if (c >= 0) {
            if (term_exit_key(c))
                break;
            if (c >= '1' && c <= '8') {
                mode = MODE_MANUAL;
                out ^= 1u << (c - '1');
            } else if (c == 'a' || c == 'A') {
                mode = MODE_MANUAL;
                out = 0xFF;
            } else if (c == 'n' || c == 'N') {
                mode = MODE_MANUAL;
                out = 0x00;
            } else if (c == 'r' || c == 'R') {
                mode = (mode == MODE_RUN) ? MODE_MANUAL : MODE_RUN;
                run_pos = 0;
                out = 0;
            } else if (c == 'b' || c == 'B') {
                mode = (mode == MODE_BLINK) ? MODE_MANUAL : MODE_BLINK;
                out = 0;
            }
            next_step = get_absolute_time();
            redraw = true;
        }

        if (mode != MODE_MANUAL && time_reached(next_step)) {
            if (mode == MODE_RUN) {
                out = 1u << run_pos;
                run_pos = (run_pos + 1) % IO_CHANNELS;
                next_step = make_timeout_time_ms(250);
            } else {
                out = out ? 0x00 : 0xFF;
                next_step = make_timeout_time_ms(500);
            }
            redraw = true;
        }

        if (redraw) {
            io_set_outputs(out);
            printf("\r  output:   ");
            print_bits(out);
            printf("  mode: %s" CLR_EOL,
                   mode == MODE_RUN ? "running light" :
                   mode == MODE_BLINK ? "blink all" : "manual");
            redraw = false;
        }
        sleep_ms(2);
    }

    io_set_outputs(0);
    io_init_inputs();
    printf("\n\nOutputs switched off, channels back to input mode.\n");
}
