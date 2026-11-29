/*
 * Selfbus IO-8x fused 35x25 FM - hardware test software
 *
 * Terminal: UART0 on JP7 (SWD/ISP header)
 *   JP7 pin 5 = TXD (GPIO16)  -> connect to RXD of the USB-UART adapter
 *   JP7 pin 3 = RXD (GPIO17)  -> connect to TXD of the USB-UART adapter
 *   JP7 pin 9 = GND
 *   115200 baud, 8N1, no flow control
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/unique_id.h"
#include "pico/platform.h"
#include "hardware/adc.h"
#include "hardware/clocks.h"
#include "hardware/watchdog.h"

#include "board.h"
#include "term.h"
#include "tests.h"

#define TESTSW_NAME "IO8 Test Software"

static void print_banner(void)
{
    printf("\n\n");
    printf("==============================================================\n");
    printf("  %s %s - %s\n", BOARD_NAME, board_version_str(), TESTSW_NAME);
    printf("  Version %s (git %s), built %s %s\n", TESTSW_VERSION, TESTSW_GIT_REV,
           __DATE__, __TIME__);
    printf("  MCU %s (RP2350 rev A%u), %lu MHz\n", BOARD_MCU, rp2350_chip_version(),
           (unsigned long)(clock_get_hz(clk_sys) / 1000000));
    printf("  Terminal: UART0 on JP7 (TXD pin 5, RXD pin 3), %d 8N1\n",
           PICO_DEFAULT_UART_BAUD_RATE);
    printf("==============================================================\n");
    if (watchdog_caused_reboot())
        printf("(restarted by watchdog / reboot command)\n");
}

static void print_menu(void)
{
    printf("\nMain menu\n");
    printf("  1  IO input test          (X3 IN1..IN8 live view)\n");
    printf("  2  IO output test         (drive IN1..IN8, e.g. LEDs)\n");
    printf("  3  I2C test               (bus check, scan, sensors)\n");
    printf("  4  FRAM test              (FM24CL64B @ 0x50)\n");
    printf("  5  UART test              (debug UART JP6)\n");
    printf("  6  KNX test               (JP3: BUS_V, EIB_IN, EIB_OUT)\n");
    printf("  7  Prog button / LED test (button toggles LED)\n");
    printf("  8  SHT4x test             (T/RH live, heater)\n");
    printf("  9  SGP4x test             (self test, VOC/NOx raw)\n");
    printf("  0  BME68x test            (T, p, RH, gas)\n");
    printf("  a  Automatic self test\n");
    printf("  i  System info / pin map\n");
    printf("  t  Temperature / ADC calibration\n");
    printf("  h  Help        m  Menu        r  Reboot\n");
}

static void print_help(void)
{
    printf("\nHelp\n");
    printf("----\n");
    printf("Select a test by pressing its key in the main menu. Inside a test,\n");
    printf("'q' or ESC returns to the main menu. Live views update in place.\n\n");
    printf("1 IO input   Shows the logic level of IN1..IN8 on X3 and logs every\n");
    printf("             change. '1' = voltage applied, '0' = open/low. IN1..IN3\n");
    printf("             are also shown as analog voltage (ADC). All channels that\n");
    printf("             toggled at least once are reported as OK on exit.\n");
    printf("2 IO output  Drives IN1..IN8 high (3.3 V via 150R). Keys 1..8 toggle,\n");
    printf("             a/n = all on/off, r = running light, b = blink.\n");
    printf("             Connect LEDs with series resistor from X3.3..10 to X3.1 (GND).\n");
    printf("3 I2C        Checks that SDA/SCL idle high (tries a bus recovery if SDA\n");
    printf("             is stuck), then scans 0x08..0x77 on I2C1 (JP1, JP5, U1).\n");
    printf("             Known sensors are identified by command: SHT4x (serial,\n");
    printf("             T/RH), SGP4x (serial, self test), BME68x/BME280 (chip ID).\n");
    printf("4 FRAM       Detects the FM24CL64B at 0x50, checks the size by address\n");
    printf("             aliasing, quick or full pattern test. The memory content is\n");
    printf("             saved and restored. Hex dump available.\n");
    printf("5 UART       Debug UART1 on JP6 (pin 1 TXD, pin 2 RXD). Loopback test\n");
    printf("             with jumper pin 1-2 at 9600..921600 baud, test string output,\n");
    printf("             or transparent bridge to the terminal (exit: ESC 3x or Ctrl-X).\n");
    printf("6 KNX        JP3: monitor BUS_V (ADC), EIB_IN level, edges, pulse widths\n");
    printf("             and bursts (telegrams). Transmit test sends 8 pulses of\n");
    printf("             35 us on EIB_OUT and checks the echo on EIB_IN (needs\n");
    printf("             transceiver and powered bus).\n");
    printf("7 Prog       Each press of the Prog button (JP8) toggles the Prog LED.\n");
    printf("             The LED is also lit by hardware while the button is held.\n");
    printf("8 SHT4x      Sensor board: T/RH once per second with min/max,\n");
    printf("             h = heater test (200 mW 1 s, T must rise), r = soft reset.\n");
    printf("9 SGP4x      Sensor board: serial, self test, raw VOC (SGP41: + NOx)\n");
    printf("             signal once per second, compensated with SHT4x if present.\n");
    printf("0 BME68x     Sensor board (0x76/0x77, JP2): forced mode T, pressure,\n");
    printf("             RH and gas resistance (heater 300 C / 100 ms).\n");
    printf("a Self test  Runs all tests that need no interaction.\n");
    printf("i Info       Version, chip, unique ID, clock, temperature, pin map.\n");
    printf("t Temp/ADC   On-chip temperature, enter measured 3V3 (ADC reference)\n");
    printf("             and calibrate the temperature offset (RAM only).\n");
    printf("CR/LF are ignored in menus, so terminals sending Enter are fine.\n");
    printf("r Reboot     Restarts the MCU via watchdog.\n");
}

float g_adc_vref    = 3.3f;   // measured +3V3 (ADC_AVDD)
float g_temp_offset = 0.0f;   // user calibration offset in degC

// Reads the on-chip sensor. Returns temperature incl. offset; raw/volts optional.
static float chip_temperature_ex(float *raw_out, float *volts_out, float *uncal_out)
{
    adc_init();
    adc_set_temp_sensor_enabled(true);
    adc_select_input(ADC_TEMPERATURE_CHANNEL_NUM);
    sleep_ms(2);                       // let the sensor bias settle
    for (int i = 0; i < 8; i++)
        (void)adc_read();              // discard first conversions
    uint32_t sum = 0;
    for (int i = 0; i < 256; i++)
        sum += adc_read();
    adc_set_temp_sensor_enabled(false);
    float raw = sum / 256.0f;
    float v = adc_raw_to_volts(raw);
    // RP2350 datasheet: Vbe = 0.706 V at 27 C, slope -1.721 mV/C (typical, uncalibrated)
    float t = 27.0f - (v - 0.706f) / 0.001721f;
    if (raw_out)   *raw_out = raw;
    if (volts_out) *volts_out = v;
    if (uncal_out) *uncal_out = t;
    return t + g_temp_offset;
}

static float chip_temperature(void)
{
    return chip_temperature_ex(NULL, NULL, NULL);
}

static void temp_calibration(void)
{
    printf("\n--- On-chip temperature / ADC reference ---\n");
    printf("The RP2350 sensor is uncalibrated (typ. several C error) and the ADC\n");
    printf("reference is the +3V3 rail: 1%% error on 3V3 = approx. 4 C error.\n");
    printf("Calibration values are kept in RAM only (lost on reset).\n");

    for (;;) {
        float raw, v, uncal;
        float t = chip_temperature_ex(&raw, &v, &uncal);
        printf("\nADC raw %.1f  ->  %.4f V (Vref %.3f V)\n", raw, v, g_adc_vref);
        printf("Temperature: %.1f C (uncalibrated %.1f C, offset %+.1f C)\n", t, uncal,
               g_temp_offset);
        printf("Keys: v = enter measured 3V3, c = calibrate to known temperature,\n");
        printf("      0 = reset calibration, l = live view, q/ESC = exit\ntemp> ");
        int c = term_getc();
        printf("%c\n", (c >= 0x20 && c < 0x7F) ? c : ' ');
        if (term_exit_key(c))
            break;
        char b[16];
        float f;
        switch (c) {
        case 'v': case 'V':
            printf("Measured +3V3 in volts (e.g. 3.28): ");
            if (term_readline(b, sizeof b) > 0 && sscanf(b, "%f", &f) == 1 && f > 2.5f && f < 3.8f)
                g_adc_vref = f;
            printf("Vref: %.3f V (also used for BUS_V and IN1..IN3)\n", g_adc_vref);
            break;
        case 'c': case 'C':
            printf("Actual chip/room temperature in C (e.g. 21.5): ");
            if (term_readline(b, sizeof b) > 0 && sscanf(b, "%f", &f) == 1 && f > -40 && f < 125) {
                chip_temperature_ex(NULL, NULL, &uncal);
                g_temp_offset = f - uncal;
            }
            printf("Offset: %+.1f C\n", g_temp_offset);
            break;
        case '0':
            g_adc_vref = 3.3f;
            g_temp_offset = 0.0f;
            printf("Calibration reset (Vref 3.300 V, offset 0).\n");
            break;
        case 'l': case 'L':
            printf("Live view (q/ESC = exit)\n");
            while (!term_check_abort()) {
                t = chip_temperature_ex(&raw, &v, &uncal);
                printf("\r  raw %7.1f  %.4f V  %.1f C (uncal %.1f C)" CLR_EOL, raw, v, t, uncal);
                sleep_ms(500);
            }
            printf("\n");
            break;
        default:
            break;
        }
    }
}

static void print_info(void)
{
    char id[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
    pico_get_unique_board_id_string(id, sizeof id);
    uint64_t up = time_us_64() / 1000;

    printf("\nSystem info\n");
    printf("  Software : %s %s (git %s), built %s %s\n", TESTSW_NAME, TESTSW_VERSION,
           TESTSW_GIT_REV, __DATE__, __TIME__);
    printf("  SDK      : Pico SDK %s\n", PICO_SDK_VERSION_STRING);
    printf("  Board    : %s %s\n", BOARD_NAME, board_version_str());
    printf("  MCU      : %s, RP2350 chip rev A%u\n", BOARD_MCU, rp2350_chip_version());
    printf("  Inputs   : %s\n", board_is_v1() ? "V1.9-RP2354 (add-on circuit, 1k/100R/8k2, zener)"
                                              : "V2.0 (BAT46W, 150R, 100k pull-up)");
    printf("  Unique ID: %s\n", id);
    printf("  clk_sys  : %lu Hz, clk_peri: %lu Hz\n", (unsigned long)clock_get_hz(clk_sys),
           (unsigned long)clock_get_hz(clk_peri));
    printf("  Temp     : %.1f C (on-chip sensor, offset %+.1f C, Vref %.3f V; menu t)\n",
           chip_temperature(), g_temp_offset, g_adc_vref);
    printf("  Uptime   : %llu.%03llu s\n", up / 1000, up % 1000);
    printf("  ISP_EN   : GPIO%d = %d (JP7 pin 7)\n", PIN_ISP_EN, gpio_get(PIN_ISP_EN));

    printf("\nPin map\n");
    printf("  GPIO2   PROG (LED1 + button JP8, active low)\n");
    printf("  GPIO4   DBG_TXD  JP6.1 (UART1)    GPIO5   DBG_RXD  JP6.2\n");
    printf("  GPIO16  ISP_TXD  JP7.5 (UART0)    GPIO17  ISP_RXD  JP7.3  <- terminal\n");
    printf("  GPIO18  SDA  (I2C1)               GPIO19  SCL\n");
    printf("  GPIO23  ISP_EN   JP7.7\n");
    printf("  GPIO24  EIB_OUT  JP3.1            GPIO25  EIB_IN   JP3.3\n");
    printf("  GPIO29  BUS_V    JP3.2 (ADC3)\n");
    for (int i = 0; i < IO_CHANNELS; i++)
        printf("  GPIO%-2d  %s -> IN%d  X3.%d%s\n", io_ch[i].gpio, io_ch[i].net, i + 1,
               io_ch[i].x3_pin, (i == 5 || i == 6) ? "  (IO6/IO7 crossed)" : "");
}

static void startup_blink(void)
{
    for (int i = 0; i < 3; i++) {
        prog_led(true);
        sleep_ms(80);
        prog_led(false);
        sleep_ms(120);
    }
}

int main(void)
{
    stdio_init_all();

    prog_init();
    io_init_inputs();
    knx_init();
    gpio_init(PIN_ISP_EN);
    gpio_set_dir(PIN_ISP_EN, GPIO_IN);
    gpio_pull_up(PIN_ISP_EN);

    startup_blink();
    sleep_ms(100);
    term_flush_input();

    print_banner();
    // SGP4x hotplate keeps running across an MCU reset - switch it off
    if (i2c_bus_lines_ok(false)) {
        i2c_bus_init(100 * 1000);
        if (sgp4x_heater_off())
            printf("SGP4x found at 0x59: hotplate switched off.\n");
    }
    printf("Type 'h' for help, 'm' for the menu.\n");
    print_menu();

    for (;;) {
        printf("\nio8> ");
        int c = term_getc();
        if (c == '\r' || c == '\n')
            continue;
        printf("%c\n", (c >= 0x20 && c < 0x7F) ? c : ' ');

        switch (c) {
        case '1': test_io_input();  break;
        case '2': test_io_output(); break;
        case '3': test_i2c();       break;
        case '4': test_fram();      break;
        case '5': test_uart();      break;
        case '6': test_knx();       break;
        case '7': test_prog();      break;
        case '8': test_sht4x();     break;
        case '9': test_sgp4x();     break;
        case '0': test_bme68x();    break;
        case 'a': case 'A': run_selftest(); break;
        case 'i': case 'I': print_info();   break;
        case 't': case 'T': temp_calibration(); break;
        case 'h': case 'H': case '?': print_help(); break;
        case 'm': case 'M': print_menu(); break;
        case 'v': case 'V': print_banner(); break;
        case 'r': case 'R':
            printf("Rebooting ...\n");
            stdio_flush();
            sleep_ms(50);
            watchdog_reboot(0, 0, 10);
            for (;;) tight_loop_contents();
        default:
            printf("Unknown command '%c' - press 'h' for help.\n",
                   (c >= 0x20 && c < 0x7F) ? c : '?');
            break;
        }
    }
}
