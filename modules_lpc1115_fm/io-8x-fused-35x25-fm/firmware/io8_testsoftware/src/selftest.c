/*
 * Automatic quick self test (no user interaction except optional jumpers).
 */
#include "tests.h"
#include "board.h"
#include "term.h"
#include "pico/stdlib.h"

static int n_pass, n_fail;

static void report(const char *name, bool ok, const char *info)
{
    printf("  %-34s ", name);
    term_result(ok);
    if (info && *info)
        printf("  %s", info);
    printf("\n");
    if (ok) n_pass++; else n_fail++;
}

void run_selftest(void)
{
    char info[64];
    n_pass = n_fail = 0;
    printf("\n--- Automatic self test ---\n");

    // Prog pin: button released -> pin high with LED off
    prog_led(false);
    sleep_ms(2);
    report("Prog pin idle (button released)", !prog_button_pressed(), "");

    // I2C lines and FRAM
    bool bus_ok = i2c_bus_lines_ok(false);
    report("I2C bus lines idle high", bus_ok, "");
    if (bus_ok) {
        i2c_bus_init(400 * 1000);
        int n = i2c_scan(false);
        snprintf(info, sizeof info, "%d device(s) on bus", n);
        report("I2C scan", n > 0, info);
        bool present = fram_present();
        report("FRAM present (0x50)", present, "");
        if (present)
            report("FRAM quick write/verify (preserving)", fram_quick_test(false), "");
        // Optional sensor board: only reported if something answers
        int n_sens, n_ok;
        i2c_bus_init(100 * 1000);
        n_ok = sensors_identify(false, &n_sens);
        if (n_sens > 0) {
            snprintf(info, sizeof info, "%d of %d sensor(s) OK", n_ok, n_sens);
            report("Sensors (SHT4x/SGP4x/BME68x)", n_ok == n_sens, info);
        }
    }

    // UART loopback (only meaningful with a jumper on JP6)
    bool lb = uart_loopback_test(false);
    report("UART1 loopback JP6 (needs jumper)", lb, lb ? "" : "fails without TXD-RXD jumper");

    // KNX: informational values
    knx_init();
    float v = knx_bus_v_pin();
    snprintf(info, sizeof info, "%.3f V at pin, EIB_IN=%d", v, gpio_get(PIN_EIB_IN));
    report("KNX BUS_V (JP3.2) measured", true, info);

    // Inputs: informational
    io_init_inputs();
    sleep_ms(1);
    uint8_t in = io_read_all();
    snprintf(info, sizeof info, "IN1..8 = %d%d%d%d%d%d%d%d",
             in & 1, (in >> 1) & 1, (in >> 2) & 1, (in >> 3) & 1,
             (in >> 4) & 1, (in >> 5) & 1, (in >> 6) & 1, (in >> 7) & 1);
    report("IO inputs read", true, info);

    printf("\nResult: %d passed, %d failed\n", n_pass, n_fail);
    printf("Interactive tests (IO, Prog button, KNX transmit) must be run manually.\n");
}
