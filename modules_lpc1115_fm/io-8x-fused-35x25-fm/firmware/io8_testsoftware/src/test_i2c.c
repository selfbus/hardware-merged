/*
 * I2C1 test: bus line check, bus recovery, device scan.
 * SDA = GPIO18, SCL = GPIO19, external pull-ups R18/R20 3.3k.
 * Connectors: JP5 (3V3, GND, SCL, SDA), JP1 (SCL, SDA, 3V3 fused, GND).
 */
#include "tests.h"
#include "board.h"
#include "term.h"
#include "pico/stdlib.h"
#include "hardware/i2c.h"

#define I2C_PORT i2c1

static bool i2c_active;

static const char *i2c_device_name(uint8_t addr)
{
    if (addr == FRAM_I2C_ADDR)           return "FM24CL64B FRAM (on-board U1)";
    if (addr >= 0x50 && addr <= 0x57)    return "EEPROM / FRAM";
    if (addr >= 0x20 && addr <= 0x27)    return "IO expander (PCF8574/MCP23017)";
    if (addr >= 0x38 && addr <= 0x3F)    return "IO expander (PCF8574A)";
    const char *s = sensor_name(addr);
    if (s)                               return s;
    if (addr == 0x40)                    return "Sensor (HDC/INA)";
    if (addr == 0x48 || addr == 0x49)    return "Temp sensor / ADC (LM75/ADS1x15)";
    if (addr == 0x68)                    return "RTC (DS1307/DS3231) / IMU";
    return "";
}

void i2c_bus_init(uint32_t baud)
{
    i2c_init(I2C_PORT, baud);
    gpio_set_function(PIN_SDA, GPIO_FUNC_I2C);
    gpio_set_function(PIN_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(PIN_SDA);
    gpio_pull_up(PIN_SCL);
    i2c_active = true;
}

static void i2c_bus_release(void)
{
    if (i2c_active) {
        i2c_deinit(I2C_PORT);
        i2c_active = false;
    }
    gpio_init(PIN_SDA);
    gpio_init(PIN_SCL);
    gpio_set_dir(PIN_SDA, GPIO_IN);
    gpio_set_dir(PIN_SCL, GPIO_IN);
    gpio_pull_up(PIN_SDA);
    gpio_pull_up(PIN_SCL);
}

// Clocks SCL up to 9 times until a stuck slave releases SDA, then STOP.
static bool i2c_bus_recover(void)
{
    gpio_put(PIN_SCL, 0);
    for (int i = 0; i < 9 && !gpio_get(PIN_SDA); i++) {
        gpio_set_dir(PIN_SCL, GPIO_OUT);  // SCL low
        busy_wait_us(5);
        gpio_set_dir(PIN_SCL, GPIO_IN);   // SCL released (high)
        busy_wait_us(5);
    }
    // STOP condition: SDA low -> high while SCL high
    gpio_put(PIN_SDA, 0);
    gpio_set_dir(PIN_SDA, GPIO_OUT);
    busy_wait_us(5);
    gpio_set_dir(PIN_SDA, GPIO_IN);
    busy_wait_us(5);
    return gpio_get(PIN_SDA) && gpio_get(PIN_SCL);
}

bool i2c_bus_lines_ok(bool verbose)
{
    i2c_bus_release();
    sleep_us(50);
    bool sda = gpio_get(PIN_SDA), scl = gpio_get(PIN_SCL);
    if (verbose)
        printf("Bus idle levels: SDA=%s SCL=%s ", sda ? "high" : "LOW", scl ? "high" : "LOW");
    if (!scl) {
        if (verbose) {
            term_result(false);
            printf("\n  SCL stuck low: short to GND or missing pull-up (R18)?\n");
        }
        return false;
    }
    if (!sda) {
        if (verbose)
            printf("\n  SDA stuck low - trying bus recovery (9 clocks + STOP)... ");
        bool ok = i2c_bus_recover();
        if (verbose) {
            printf("%s ", ok ? "released" : "still low");
            term_result(ok);
            printf("\n");
        }
        return ok;
    }
    if (verbose) {
        term_result(true);
        printf("\n");
    }
    return true;
}

bool i2c_probe(uint8_t addr)
{
    uint8_t dummy;
    return i2c_read_timeout_us(I2C_PORT, addr, &dummy, 1, false, 3000) >= 0;
}

int i2c_scan(bool verbose)
{
    int found = 0;
    uint8_t addrs[112];

    if (verbose) {
        printf("\n     0  1  2  3  4  5  6  7  8  9  A  B  C  D  E  F\n");
    }
    for (int addr = 0; addr < 0x80; addr++) {
        if (verbose && (addr % 16) == 0)
            printf("%02X: ", addr);
        bool reserved = (addr < 0x08) || (addr > 0x77);
        bool ack = !reserved && i2c_probe((uint8_t)addr);
        // Sensirion sensors NACK a read header without prior command
        if (!reserved && !ack)
            ack = sensor_probe((uint8_t)addr);
        if (ack)
            addrs[found++] = (uint8_t)addr;
        if (verbose) {
            if (reserved)
                printf("   ");
            else if (ack)
                printf("%02X ", addr);
            else
                printf("-- ");
            if ((addr % 16) == 15)
                printf("\n");
        }
    }
    if (verbose) {
        printf("\n%d device(s) found.\n", found);
        for (int i = 0; i < found; i++)
            printf("  0x%02X  %s\n", addrs[i], i2c_device_name(addrs[i]));
    }
    return found;
}

void test_i2c(void)
{
    printf("\n--- I2C test (I2C1: SDA=GPIO18, SCL=GPIO19; JP1, JP5) ---\n");

    if (!i2c_bus_lines_ok(true)) {
        printf("Bus not usable, scan skipped.\n");
        i2c_bus_release();
        return;
    }

    for (;;) {
        i2c_bus_init(100 * 1000);
        printf("\nScanning at 100 kHz ...");
        i2c_scan(true);

        bool fram = i2c_probe(FRAM_I2C_ADDR);
        printf("\nOn-board FRAM at 0x%02X: %s ", FRAM_I2C_ADDR, fram ? "found" : "NOT found");
        term_result(fram);
        printf("\n");
        sensors_identify(true, NULL);
        printf("\nKeys: s = scan again, q/ESC = exit\n");

        int c = term_getc();
        if (c != 's' && c != 'S')
            break;
    }
    i2c_bus_release();
}
