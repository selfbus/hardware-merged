/*
 * Identification of known I2C sensors (sensor breakout board
 * sensors_sht4x_sgp4x_bme68x and compatible).
 *
 * Sensirion sensors (SHT4x, SGP4x) do NOT acknowledge a read header unless a
 * command was issued before and data is ready. A plain 1-byte read probe
 * (as used by the bus scan) therefore misses them. They are detected here by
 * sending a harmless command (read serial number) and checking the ACK and
 * the CRC of the answer.
 *
 *   SHT4x   0x44 / 0x45 / 0x46  serial 0x89, measurement 0xFD
 *   SGP4x   0x59                serial 0x3682, self test 0x280E
 *   BME68x  0x76 / 0x77         chip ID reg 0xD0 = 0x61, variant reg 0xF0
 *           (also BME280 0x60, BMP280 0x58, BMP180 0x55)
 */
#include "tests.h"
#include "board.h"
#include "term.h"
#include "pico/stdlib.h"
#include "hardware/i2c.h"

#define I2C_PORT i2c1

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

// Sensirion CRC-8: polynomial 0x31, init 0xFF
static uint8_t sensirion_crc(const uint8_t *d, int n)
{
    uint8_t crc = 0xFF;
    for (int i = 0; i < n; i++) {
        crc ^= d[i];
        for (int b = 0; b < 8; b++)
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
    }
    return crc;
}

// Checks the CRC of n_words 16-bit words (each followed by its CRC byte)
// and extracts the words.
static bool sensirion_words(const uint8_t *buf, int n_words, uint16_t *words)
{
    for (int i = 0; i < n_words; i++) {
        const uint8_t *p = buf + 3 * i;
        if (sensirion_crc(p, 2) != p[2])
            return false;
        words[i] = (uint16_t)((p[0] << 8) | p[1]);
    }
    return true;
}

static bool i2c_write_ok(uint8_t addr, const uint8_t *d, size_t n)
{
    return i2c_write_timeout_us(I2C_PORT, addr, d, n, false, 3000) == (int)n;
}

static bool i2c_read_ok(uint8_t addr, uint8_t *d, size_t n)
{
    return i2c_read_timeout_us(I2C_PORT, addr, d, n, false, 3000 + n * 100) == (int)n;
}

// Sends a 1- or 2-byte Sensirion command, waits, reads n_words words + CRC.
static bool sensirion_cmd_read(uint8_t addr, uint16_t cmd, bool cmd16,
                               uint32_t wait_ms, uint16_t *words, int n_words)
{
    uint8_t c[2] = { (uint8_t)(cmd >> 8), (uint8_t)cmd };
    bool ok = cmd16 ? i2c_write_ok(addr, c, 2) : i2c_write_ok(addr, &c[1], 1);
    if (!ok)
        return false;
    sleep_ms(wait_ms);
    uint8_t buf[9];
    if (!i2c_read_ok(addr, buf, (size_t)(3 * n_words)))
        return false;
    return sensirion_words(buf, n_words, words);
}

static bool reg_read(uint8_t addr, uint8_t reg, uint8_t *val)
{
    if (i2c_write_timeout_us(I2C_PORT, addr, &reg, 1, true, 3000) != 1)
        return false;
    return i2c_read_ok(addr, val, 1);
}

// ---------------------------------------------------------------------------
// SGP4x hotplate off
// After a raw measurement the SGP4x keeps its hotplate on until "heater off"
// (0x3615) is sent. An MCU reset does not power-cycle the sensor board, so a
// test aborted by reset/reflash leaves the hotplate heating the board
// (~10 mW, 1-2.5 K on the SHT4x). Returns true if an SGP4x acknowledged.
// ---------------------------------------------------------------------------
bool sgp4x_heater_off(void)
{
    uint8_t off[2] = { 0x36, 0x15 };
    return i2c_write_ok(0x59, off, 2);
}

// ---------------------------------------------------------------------------
// Presence probe for the bus scan (addresses that do not ACK a read header)
// ---------------------------------------------------------------------------

bool sensor_probe(uint8_t addr)
{
    uint16_t w[3];
    if (addr >= 0x44 && addr <= 0x46)
        return sensirion_cmd_read(addr, 0x89, false, 2, w, 2);
    if (addr == 0x59)
        return sensirion_cmd_read(addr, 0x3682, true, 2, w, 3);
    return false;
}

const char *sensor_name(uint8_t addr)
{
    if (addr >= 0x44 && addr <= 0x46) return "SHT4x humidity/temperature";
    if (addr == 0x59)                 return "SGP4x VOC (SGP40/SGP41)";
    if (addr == 0x76 || addr == 0x77) return "BME68x / BME280 / BMP280";
    return NULL;
}

// ---------------------------------------------------------------------------
// Detailed identification
// ---------------------------------------------------------------------------

static bool sht4x_check(uint8_t addr, bool verbose)
{
    uint16_t s[2], w[2];
    if (!sensirion_cmd_read(addr, 0x89, false, 2, s, 2))
        return false;
    // High precision measurement, max. 8.3 ms
    bool meas = sensirion_cmd_read(addr, 0xFD, false, 10, w, 2);
    if (verbose) {
        printf("  0x%02X  SHT4x       serial %04X%04X", addr, s[0], s[1]);
        if (meas) {
            float t  = -45.0f + 175.0f * w[0] / 65535.0f;
            float rh = -6.0f + 125.0f * w[1] / 65535.0f;
            if (rh < 0) rh = 0;
            if (rh > 100) rh = 100;
            printf(", T = %.2f C, RH = %.1f %% ", t, rh);
        } else {
            printf(", measurement FAILED ");
        }
        term_result(meas);
        printf("\n");
    }
    return meas;
}

static bool sgp4x_check(uint8_t addr, bool verbose)
{
    uint16_t s[3], r = 0;
    if (!sensirion_cmd_read(addr, 0x3682, true, 2, s, 3))
        return false;
    if (verbose) {
        printf("  0x%02X  SGP4x       serial %04X%04X%04X, self test (320 ms) ... ",
               addr, s[0], s[1], s[2]);
    }
    // Execute self test: 0xD400 = all tests passed, 0x4B00 = failed
    bool st = sensirion_cmd_read(addr, 0x280E, true, 330, &r, 1) && r == 0xD400;
    // Heater off / idle
    sgp4x_heater_off();
    if (verbose) {
        printf("0x%04X ", r);
        term_result(st);
        printf("\n");
    }
    return st;
}

static bool bme_check(uint8_t addr, bool verbose)
{
    uint8_t id, var = 0;
    if (!reg_read(addr, 0xD0, &id))
        return false;
    const char *name;
    bool known = true;
    switch (id) {
    case 0x61:
        reg_read(addr, 0xF0, &var);
        name = (var == 0x01) ? "BME688" : "BME680";
        break;
    case 0x60: name = "BME280"; break;
    case 0x58: name = "BMP280"; break;
    case 0x55: name = "BMP180"; break;
    default:   name = "unknown"; known = false; break;
    }
    if (verbose) {
        printf("  0x%02X  %-11s chip ID 0x%02X", addr, name, id);
        if (id == 0x61)
            printf(", variant 0x%02X", var);
        printf(" ");
        term_result(known);
        printf("\n");
    }
    return known;
}

// Identifies all known sensors. Returns the number of sensors found and OK.
// *n_found receives the number of sensors that answered at all.
int sensors_identify(bool verbose, int *n_found)
{
    static const uint8_t sht[] = { 0x44, 0x45, 0x46 };
    static const uint8_t bme[] = { 0x76, 0x77 };
    uint16_t w[3];
    uint8_t id;
    int found = 0, ok = 0;

    if (verbose)
        printf("\nKnown sensors (command based detection):\n");

    for (unsigned i = 0; i < sizeof sht; i++) {
        if (sensirion_cmd_read(sht[i], 0x89, false, 2, w, 2)) {
            found++;
            ok += sht4x_check(sht[i], verbose);
        }
    }
    if (sensirion_cmd_read(0x59, 0x3682, true, 2, w, 3)) {
        found++;
        ok += sgp4x_check(0x59, verbose);
    }
    for (unsigned i = 0; i < sizeof bme; i++) {
        if (reg_read(bme[i], 0xD0, &id)) {
            found++;
            ok += bme_check(bme[i], verbose);
        }
    }
    if (verbose && found == 0)
        printf("  none (SHT4x 0x44-0x46, SGP4x 0x59, BME68x 0x76/0x77)\n");
    if (n_found)
        *n_found = found;
    return ok;
}

// ===========================================================================
// Interactive sensor tests (menu keys 8, 9, 0)
// ===========================================================================

// Prepares the bus. Returns false (with message) if it is not usable.
static bool sensor_test_begin(const char *title)
{
    printf("\n--- %s ---\n", title);
    if (!i2c_bus_lines_ok(false)) {
        printf("I2C bus lines not idle high - run the I2C test (3) first. ");
        term_result(false);
        printf("\n");
        return false;
    }
    i2c_bus_init(100 * 1000);
    return true;
}

// Waits up to ms milliseconds for a key. Returns the key or -1.
static int wait_key_ms(uint32_t ms)
{
    absolute_time_t end = make_timeout_time_ms(ms);
    while (!time_reached(end)) {
        int c = term_getc_nb();
        if (c >= 0)
            return c;
        sleep_ms(5);
    }
    return -1;
}

static int sht4x_find(void)
{
    uint16_t w[2];
    for (uint8_t a = 0x44; a <= 0x46; a++)
        if (sensirion_cmd_read(a, 0x89, false, 2, w, 2))
            return a;
    return -1;
}

static bool sht4x_measure(uint8_t addr, uint8_t cmd, uint32_t wait_ms, float *t, float *rh)
{
    uint16_t w[2];
    if (!sensirion_cmd_read(addr, cmd, false, wait_ms, w, 2))
        return false;
    *t  = -45.0f + 175.0f * w[0] / 65535.0f;
    *rh = -6.0f + 125.0f * w[1] / 65535.0f;
    if (*rh < 0)   *rh = 0;
    if (*rh > 100) *rh = 100;
    return true;
}

// ---------------------------------------------------------------------------
// SHT4x: live T/RH, heater test, soft reset
// ---------------------------------------------------------------------------
void test_sht4x(void)
{
    if (!sensor_test_begin("SHT4x test (humidity / temperature)"))
        return;
    // Make sure a left-over SGP4x hotplate does not heat the board
    if (sgp4x_heater_off())
        printf("SGP4x at 0x59: hotplate switched off (wait ~1 min for the board to cool)\n");
    int addr = sht4x_find();
    if (addr < 0) {
        printf("No SHT4x found at 0x44..0x46. ");
        term_result(false);
        printf("\n");
        return;
    }
    uint16_t s[2];
    sensirion_cmd_read((uint8_t)addr, 0x89, false, 2, s, 2);
    printf("SHT4x at 0x%02X, serial %04X%04X\n", addr, s[0], s[1]);
    printf("Keys: h = heater test (200 mW, 1 s), r = soft reset, q/ESC = exit\n\n");

    float tmin = 1e9f, tmax = -1e9f, hmin = 1e9f, hmax = -1e9f;
    unsigned n = 0, errors = 0;
    for (;;) {
        float t, rh;
        if (sht4x_measure((uint8_t)addr, 0xFD, 10, &t, &rh)) {
            n++;
            if (t < tmin) tmin = t;
            if (t > tmax) tmax = t;
            if (rh < hmin) hmin = rh;
            if (rh > hmax) hmax = rh;
            printf("  #%-5u T = %6.2f C   RH = %5.1f %%   (T %.2f..%.2f, RH %.1f..%.1f)\n",
                   n, t, rh, tmin, tmax, hmin, hmax);
        } else {
            errors++;
            printf("  measurement FAILED (%u errors)\n", errors);
        }

        int c = wait_key_ms(1000);
        if (term_exit_key(c))
            break;
        if (c == 'h' || c == 'H') {
            float t0 = 0, h0 = 0, t1 = 0, h1 = 0;
            bool ok = sht4x_measure((uint8_t)addr, 0xFD, 10, &t0, &h0);
            // 0x39: heater 200 mW for 1 s, followed by a measurement
            ok = ok && sht4x_measure((uint8_t)addr, 0x39, 1150, &t1, &h1);
            printf("  Heater: T %.2f -> %.2f C (%+.2f K), RH %.1f -> %.1f %% ",
                   t0, t1, t1 - t0, h0, h1);
            term_result(ok && (t1 - t0) > 1.0f);
            printf("\n");
            tmin = 1e9f; tmax = -1e9f; hmin = 1e9f; hmax = -1e9f;
        } else if (c == 'r' || c == 'R') {
            uint8_t cmd = 0x94;
            bool ok = i2c_write_ok((uint8_t)addr, &cmd, 1);
            sleep_ms(2);
            ok = ok && sht4x_find() == addr;
            printf("  Soft reset ");
            term_result(ok);
            printf("\n");
        }
    }
    printf("%u measurements, %u errors ", n, errors);
    term_result(n > 0 && errors == 0);
    printf("\n");
}

// ---------------------------------------------------------------------------
// SGP4x: self test, raw VOC (SGP40) or VOC + NOx (SGP41) signal
// ---------------------------------------------------------------------------

// Writes a Sensirion command with arguments (words get their CRC appended).
static bool sensirion_cmd_args(uint8_t addr, uint16_t cmd, const uint16_t *args, int n_args)
{
    uint8_t buf[2 + 3 * 2];
    int n = 0;
    buf[n++] = (uint8_t)(cmd >> 8);
    buf[n++] = (uint8_t)cmd;
    for (int i = 0; i < n_args; i++) {
        buf[n++] = (uint8_t)(args[i] >> 8);
        buf[n++] = (uint8_t)args[i];
        buf[n] = sensirion_crc(&buf[n - 2], 2);
        n++;
    }
    return i2c_write_ok(addr, buf, (size_t)n);
}

static bool sgp4x_measure(uint8_t addr, bool sgp41, bool conditioning,
                          float t, float rh, uint16_t *voc, uint16_t *nox)
{
    // Compensation parameters as ticks (default: 50 %RH, 25 C)
    uint16_t args[2] = {
        (uint16_t)(rh * 65535.0f / 100.0f + 0.5f),
        (uint16_t)((t + 45.0f) * 65535.0f / 175.0f + 0.5f),
    };
    uint16_t cmd = !sgp41 ? 0x260F : (conditioning ? 0x2612 : 0x2619);
    if (!sensirion_cmd_args(addr, cmd, args, 2))
        return false;
    sleep_ms(sgp41 ? 55 : 32);
    uint8_t buf[6];
    int n_words = (sgp41 && !conditioning) ? 2 : 1;
    if (!i2c_read_ok(addr, buf, (size_t)(3 * n_words)))
        return false;
    uint16_t w[2] = { 0, 0 };
    if (!sensirion_words(buf, n_words, w))
        return false;
    *voc = w[0];
    *nox = w[1];
    return true;
}

static bool sgp4x_self_test(uint8_t addr)
{
    uint16_t r = 0;
    printf("  Self test (320 ms) ... ");
    bool ok = sensirion_cmd_read(addr, 0x280E, true, 330, &r, 1) && r == 0xD400;
    printf("0x%04X ", r);
    term_result(ok);
    printf("\n");
    return ok;
}

void test_sgp4x(void)
{
    const uint8_t addr = 0x59;
    if (!sensor_test_begin("SGP4x test (VOC / NOx gas sensor)"))
        return;
    uint16_t s[3];
    if (!sensirion_cmd_read(addr, 0x3682, true, 2, s, 3)) {
        printf("No SGP4x found at 0x59. ");
        term_result(false);
        printf("\n");
        return;
    }
    printf("SGP4x at 0x%02X, serial %04X%04X%04X\n", addr, s[0], s[1], s[2]);
    sgp4x_self_test(addr);

    // SGP40 answers 0x260F with one word; SGP41 does not know that command.
    uint16_t voc, nox;
    bool sgp41 = false;
    if (!sgp4x_measure(addr, false, false, 25.0f, 50.0f, &voc, &nox)) {
        sleep_ms(2);
        if (sgp4x_measure(addr, true, true, 25.0f, 50.0f, &voc, &nox))
            sgp41 = true;
        else {
            printf("Raw signal command not accepted (neither SGP40 nor SGP41). ");
            term_result(false);
            printf("\n");
            return;
        }
    }
    int sht = sht4x_find();
    printf("Type: %s, humidity compensation: %s\n", sgp41 ? "SGP41 (VOC + NOx)" : "SGP40 (VOC)",
           sht >= 0 ? "from SHT4x" : "default 50 %RH / 25 C");
    printf("Raw ticks, 1 measurement/s. The signal needs ~1 min to settle after\n"
           "power-up; breathing on the sensor or alcohol lowers SRAW_VOC.\n");
    printf("Keys: s = self test, q/ESC = exit\n\n");

    unsigned n = 0, errors = 0;
    uint16_t vmin = 0xFFFF, vmax = 0;
    for (;;) {
        float t = 25.0f, rh = 50.0f;
        bool comp = sht >= 0 && sht4x_measure((uint8_t)sht, 0xFD, 10, &t, &rh);
        // SGP41: conditioning for the first 10 s (NOx pixel), then measure
        bool cond = sgp41 && n < 10;
        if (sgp4x_measure(addr, sgp41, cond, t, rh, &voc, &nox)) {
            n++;
            if (voc < vmin) vmin = voc;
            if (voc > vmax) vmax = voc;
            printf("  #%-5u SRAW_VOC = %5u", n, voc);
            if (sgp41)
                cond ? printf("   (conditioning)  ") : printf("   SRAW_NOX = %5u", nox);
            printf("   min %u max %u", vmin, vmax);
            if (comp)
                printf("   [%.1f C, %.0f %%RH]", t, rh);
            printf("\n");
        } else {
            errors++;
            printf("  measurement FAILED (%u errors)\n", errors);
        }

        int c = wait_key_ms(sgp41 ? 940 : 960);
        if (term_exit_key(c))
            break;
        if (c == 's' || c == 'S')
            sgp4x_self_test(addr);
    }
    // Hotplate off
    sgp4x_heater_off();
    printf("%u measurements, %u errors, heater off ", n, errors);
    term_result(n > 0 && errors == 0);
    printf("\n");
}

// ---------------------------------------------------------------------------
// BME68x (BME680 / BME688): forced mode T, p, RH and gas resistance
// Compensation: floating point formulas of the Bosch BME68x API.
// ---------------------------------------------------------------------------

typedef struct {
    uint16_t t1; int16_t t2; int8_t t3;
    uint16_t p1; int16_t p2; int8_t p3; int16_t p4, p5; int8_t p6, p7;
    int16_t p8, p9; uint8_t p10;
    uint16_t h1, h2; int8_t h3, h4, h5; uint8_t h6; int8_t h7;
    int8_t gh1; int16_t gh2; int8_t gh3;
    uint8_t res_heat_range; int8_t res_heat_val; int8_t range_sw_err;
    bool high_variant;   // BME688
} bme_calib_t;

static bool reg_read_n(uint8_t addr, uint8_t reg, uint8_t *d, size_t n)
{
    if (i2c_write_timeout_us(I2C_PORT, addr, &reg, 1, true, 3000) != 1)
        return false;
    return i2c_read_ok(addr, d, n);
}

static bool reg_write(uint8_t addr, uint8_t reg, uint8_t val)
{
    uint8_t b[2] = { reg, val };
    return i2c_write_ok(addr, b, 2);
}

static bool bme_read_calib(uint8_t addr, bme_calib_t *c)
{
    uint8_t d[42];
    if (!reg_read_n(addr, 0x8A, d, 23) || !reg_read_n(addr, 0xE1, d + 23, 14) ||
        !reg_read_n(addr, 0x00, d + 37, 5))
        return false;
#define U16(i) ((uint16_t)((d[(i) + 1] << 8) | d[i]))
    c->t1 = U16(31);            c->t2 = (int16_t)U16(0);  c->t3 = (int8_t)d[2];
    c->p1 = U16(4);             c->p2 = (int16_t)U16(6);  c->p3 = (int8_t)d[8];
    c->p4 = (int16_t)U16(10);   c->p5 = (int16_t)U16(12);
    c->p7 = (int8_t)d[14];      c->p6 = (int8_t)d[15];
    c->p8 = (int16_t)U16(18);   c->p9 = (int16_t)U16(20); c->p10 = d[22];
    c->h2 = (uint16_t)((d[23] << 4) | (d[24] >> 4));
    c->h1 = (uint16_t)((d[25] << 4) | (d[24] & 0x0F));
    c->h3 = (int8_t)d[26]; c->h4 = (int8_t)d[27]; c->h5 = (int8_t)d[28];
    c->h6 = d[29];         c->h7 = (int8_t)d[30];
    c->gh2 = (int16_t)U16(33); c->gh1 = (int8_t)d[35]; c->gh3 = (int8_t)d[36];
    c->res_heat_val   = (int8_t)d[37];
    c->res_heat_range = (d[39] & 0x30) >> 4;
    c->range_sw_err   = (int8_t)(((int8_t)d[41]) >> 4);
#undef U16
    uint8_t var = 0;
    reg_read(addr, 0xF0, &var);
    c->high_variant = (var == 0x01);
    return true;
}

static uint8_t bme_res_heat(const bme_calib_t *c, float target, float amb)
{
    float var1 = c->gh1 / 16.0f + 49.0f;
    float var2 = (c->gh2 / 32768.0f) * 0.0005f + 0.00235f;
    float var3 = c->gh3 / 1024.0f;
    float var4 = var1 * (1.0f + var2 * target);
    float var5 = var4 + var3 * amb;
    float r = 3.4f * (var5 * (4.0f / (4.0f + c->res_heat_range)) *
                      (1.0f / (1.0f + c->res_heat_val * 0.002f)) - 25.0f);
    return (uint8_t)(r < 0 ? 0 : (r > 255 ? 255 : r));
}

typedef struct { float t, p, h, gas; bool gas_valid, heat_stab; } bme_data_t;

static bool bme_measure(uint8_t addr, const bme_calib_t *c, float amb, bme_data_t *out)
{
    // Heater profile 0: 300 C for 100 ms (gas_wait = 25 * 4 ms)
    bool ok = reg_write(addr, 0x5A, bme_res_heat(c, 300.0f, amb)) &&
              reg_write(addr, 0x64, 0x40 | 25) &&
              reg_write(addr, 0x71, c->high_variant ? 0x20 : 0x10) &&  // run_gas, nb_conv 0
              reg_write(addr, 0x72, 0x01) &&           // osrs_h x1
              reg_write(addr, 0x75, 0x00) &&           // IIR filter off
              reg_write(addr, 0x74, (2 << 5) | (5 << 2) | 0x01);  // osrs_t x2, osrs_p x16, forced
    if (!ok)
        return false;

    uint8_t d[17];   // 0x1D..0x2D, index = register - 0x1D
    absolute_time_t end = make_timeout_time_ms(500);
    do {
        sleep_ms(20);
        if (!reg_read_n(addr, 0x1D, d, sizeof d))
            return false;
    } while (!(d[0] & 0x80) && !time_reached(end));
    if (!(d[0] & 0x80))
        return false;

    uint32_t adc_p = ((uint32_t)d[2] << 12) | ((uint32_t)d[3] << 4) | (d[4] >> 4);
    uint32_t adc_t = ((uint32_t)d[5] << 12) | ((uint32_t)d[6] << 4) | (d[7] >> 4);
    uint32_t adc_h = ((uint32_t)d[8] << 8) | d[9];

    // Temperature
    float v1 = (adc_t / 16384.0f - c->t1 / 1024.0f) * c->t2;
    float x  = adc_t / 131072.0f - c->t1 / 8192.0f;
    float v2 = x * x * (c->t3 * 16.0f);
    float t_fine = v1 + v2;
    out->t = t_fine / 5120.0f;

    // Pressure (Pa)
    v1 = t_fine / 2.0f - 64000.0f;
    v2 = v1 * v1 * (c->p6 / 131072.0f);
    v2 = v2 + v1 * c->p5 * 2.0f;
    v2 = v2 / 4.0f + c->p4 * 65536.0f;
    v1 = ((c->p3 * v1 * v1) / 16384.0f + c->p2 * v1) / 524288.0f;
    v1 = (1.0f + v1 / 32768.0f) * c->p1;
    float p = 1048576.0f - adc_p;
    if (v1 != 0.0f) {
        p = ((p - v2 / 4096.0f) * 6250.0f) / v1;
        v1 = c->p9 * p * p / 2147483648.0f;
        v2 = p * (c->p8 / 32768.0f);
        float v3 = (p / 256.0f) * (p / 256.0f) * (p / 256.0f) * (c->p10 / 131072.0f);
        p = p + (v1 + v2 + v3 + c->p7 * 128.0f) / 16.0f;
    } else {
        p = 0;
    }
    out->p = p;

    // Humidity
    float tc = out->t;
    v1 = adc_h - (c->h1 * 16.0f + (c->h3 / 2.0f) * tc);
    v2 = v1 * ((c->h2 / 262144.0f) *
               (1.0f + (c->h4 / 16384.0f) * tc + (c->h5 / 1048576.0f) * tc * tc));
    float h = v2 + (c->h6 / 16384.0f + (c->h7 / 2097152.0f) * tc) * v2 * v2;
    out->h = h < 0 ? 0 : (h > 100 ? 100 : h);

    // Gas resistance (Ohm)
    uint8_t gmsb = c->high_variant ? d[15] : d[13];   // 0x2C / 0x2A
    uint8_t glsb = c->high_variant ? d[16] : d[14];   // 0x2D / 0x2B
    uint16_t gas_adc = (uint16_t)((gmsb << 2) | (glsb >> 6));
    uint8_t range = glsb & 0x0F;
    out->gas_valid = glsb & 0x20;
    out->heat_stab = glsb & 0x10;
    if (c->high_variant) {
        float g1 = (float)(262144u >> range);
        float g2 = 4096.0f + ((float)gas_adc - 512.0f) * 3.0f;
        out->gas = 1000000.0f * g1 / g2;
    } else {
        static const float k1[16] = { 0, 0, 0, 0, 0, -1, 0, -0.8f, 0, 0, -0.2f, -0.5f, 0, -1, 0, 0 };
        static const float k2[16] = { 0, 0, 0, 0, 0.1f, 0.7f, 0, -0.8f, -0.1f, 0, 0, 0, 0, 0, 0, 0 };
        float g1 = 1340.0f + 5.0f * c->range_sw_err;
        float g2 = g1 * (1.0f + k1[range] / 100.0f);
        float g3 = 1.0f + k2[range] / 100.0f;
        out->gas = 1.0f / (g3 * 0.000000125f * (float)(1u << range) *
                           (((float)gas_adc - 512.0f) / g2 + 1.0f));
    }
    return true;
}

void test_bme68x(void)
{
    if (!sensor_test_begin("BME68x test (T, pressure, RH, gas)"))
        return;
    int addr = -1;
    uint8_t id = 0;
    for (uint8_t a = 0x76; a <= 0x77 && addr < 0; a++)
        if (reg_read(a, 0xD0, &id))
            addr = a;
    if (addr < 0) {
        printf("No BME68x found at 0x76/0x77 (check solder jumper JP2 on the sensor board). ");
        term_result(false);
        printf("\n");
        return;
    }
    if (id != 0x61) {
        printf("Device at 0x%02X has chip ID 0x%02X - not a BME680/BME688. ", addr, id);
        term_result(false);
        printf("\n");
        return;
    }
    reg_write((uint8_t)addr, 0xE0, 0xB6);   // soft reset
    sleep_ms(10);
    bme_calib_t cal;
    if (!bme_read_calib((uint8_t)addr, &cal)) {
        printf("Reading calibration data FAILED ");
        term_result(false);
        printf("\n");
        return;
    }
    printf("%s at 0x%02X (chip ID 0x61)\n", cal.high_variant ? "BME688" : "BME680", addr);
    printf("Forced mode, 1 measurement/s, heater 300 C / 100 ms.\n"
           "Gas resistance needs several minutes to stabilise.\n");
    printf("Keys: q/ESC = exit\n\n");

    unsigned n = 0, errors = 0;
    float amb = 25.0f;
    for (;;) {
        bme_data_t m;
        if (bme_measure((uint8_t)addr, &cal, amb, &m)) {
            n++;
            amb = m.t;
            printf("  #%-5u T = %6.2f C   p = %7.2f hPa   RH = %5.1f %%   gas = ",
                   n, m.t, m.p / 100.0f, m.h);
            if (m.gas_valid && m.heat_stab)
                printf("%7.1f kOhm\n", m.gas / 1000.0f);
            else
                printf("invalid (%s)\n", m.gas_valid ? "heater not stable" : "no gas data");
        } else {
            errors++;
            printf("  measurement FAILED (%u errors)\n", errors);
        }
        int c = wait_key_ms(800);
        if (term_exit_key(c))
            break;
    }
    reg_write((uint8_t)addr, 0x71, 0x00);   // gas off, stays in sleep mode
    printf("%u measurements, %u errors ", n, errors);
    term_result(n > 0 && errors == 0);
    printf("\n");
}
