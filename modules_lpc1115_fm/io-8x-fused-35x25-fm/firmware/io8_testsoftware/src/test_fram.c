/*
 * FRAM test: FM24CL64B (8 KiB, 2-byte addressing) on I2C1 at 0x50.
 * All write tests are non-destructive: original content is saved and
 * restored afterwards.
 */
#include <string.h>
#include "tests.h"
#include "board.h"
#include "term.h"
#include "pico/stdlib.h"
#include "hardware/i2c.h"

#define I2C_PORT    i2c1
#define FRAM_CHUNK  64

static uint8_t backup[FRAM_SIZE_BYTES];
static uint8_t buf[FRAM_SIZE_BYTES];

static bool fram_read(uint16_t addr, uint8_t *dst, size_t len)
{
    while (len) {
        size_t n = len > 256 ? 256 : len;
        uint8_t a[2] = { (uint8_t)(addr >> 8), (uint8_t)addr };
        if (i2c_write_timeout_us(I2C_PORT, FRAM_I2C_ADDR, a, 2, true, 2000) != 2)
            return false;
        if (i2c_read_timeout_us(I2C_PORT, FRAM_I2C_ADDR, dst, n, false, 2000 + n * 50) != (int)n)
            return false;
        addr += n; dst += n; len -= n;
    }
    return true;
}

static bool fram_write(uint16_t addr, const uint8_t *src, size_t len)
{
    uint8_t tmp[2 + FRAM_CHUNK];
    while (len) {
        size_t n = len > FRAM_CHUNK ? FRAM_CHUNK : len;
        tmp[0] = (uint8_t)(addr >> 8);
        tmp[1] = (uint8_t)addr;
        memcpy(&tmp[2], src, n);
        if (i2c_write_timeout_us(I2C_PORT, FRAM_I2C_ADDR, tmp, n + 2, false, 2000 + n * 50) != (int)(n + 2))
            return false;
        addr += n; src += n; len -= n;
    }
    return true;
}

bool fram_present(void)
{
    return i2c_probe(FRAM_I2C_ADDR);
}

static uint8_t pattern_byte(int pass, uint32_t a)
{
    switch (pass) {
    case 0:  return 0x55;
    case 1:  return 0xAA;
    case 2:  return (uint8_t)(a ^ (a >> 8) ^ 0x5A);
    default: return (uint8_t)~(a ^ (a >> 8) ^ 0x5A);
    }
}

// Detects address aliasing to determine the memory size (non-destructive).
static uint32_t fram_detect_size(void)
{
    static const uint32_t sizes[] = { 2048, 4096, 8192, 16384, 32768 };
    uint8_t orig0, origs, v;
    if (!fram_read(0, &orig0, 1))
        return 0;
    for (unsigned i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        uint16_t s = (uint16_t)sizes[i];
        if (!fram_read(s, &origs, 1))
            return 0;
        uint8_t m0 = 0xA5, ms = 0x5A;
        fram_write(0, &m0, 1);
        fram_write(s, &ms, 1);
        fram_read(0, &v, 1);
        bool alias = (v == ms);
        if (!alias)
            fram_write(s, &origs, 1);
        fram_write(0, &orig0, 1);
        if (alias)
            return sizes[i];
    }
    return 65536;   // no aliasing found up to 32 KiB
}

// Tests one block (read, patterns, restore). Returns number of errors.
static int fram_test_block(uint16_t addr, size_t len, bool verbose)
{
    int errors = 0;
    if (!fram_read(addr, backup, len)) {
        if (verbose) printf("  read error at 0x%04X\n", addr);
        return 1;
    }
    for (int pass = 0; pass < 4; pass++) {
        for (size_t i = 0; i < len; i++)
            buf[i] = pattern_byte(pass, addr + i);
        if (!fram_write(addr, buf, len)) { errors++; break; }
        memset(buf, 0, len);
        if (!fram_read(addr, buf, len)) { errors++; break; }
        for (size_t i = 0; i < len; i++) {
            if (buf[i] != pattern_byte(pass, addr + i)) {
                if (verbose && errors < 10)
                    printf("  mismatch @0x%04X pass %d: wrote %02X read %02X\n",
                           (unsigned)(addr + i), pass, pattern_byte(pass, addr + i), buf[i]);
                errors++;
            }
        }
    }
    // restore
    if (!fram_write(addr, backup, len) || !fram_read(addr, buf, len) ||
        memcmp(buf, backup, len) != 0) {
        if (verbose) printf("  RESTORE FAILED at 0x%04X!\n", addr);
        errors++;
    }
    return errors;
}

bool fram_quick_test(bool verbose)
{
    if (!fram_present()) {
        if (verbose) printf("  FRAM not responding at 0x%02X\n", FRAM_I2C_ADDR);
        return false;
    }
    int e = fram_test_block(0x0000, FRAM_CHUNK, verbose);
    e += fram_test_block(FRAM_SIZE_BYTES - FRAM_CHUNK, FRAM_CHUNK, verbose);
    return e == 0;
}

static void fram_full_test(void)
{
    printf("Full test of %d bytes, 4 patterns (55, AA, addr, ~addr), content is preserved.\n",
           FRAM_SIZE_BYTES);
    absolute_time_t t0 = get_absolute_time();

    if (!fram_read(0, backup, FRAM_SIZE_BYTES)) {
        printf("Read error while saving content ");
        term_result(false);
        printf("\n");
        return;
    }
    int errors = 0;
    bool aborted = false;
    for (int pass = 0; pass < 4 && !aborted; pass++) {
        printf("  pass %d: write", pass + 1);
        for (uint32_t a = 0; a < FRAM_SIZE_BYTES; a++)
            buf[a] = pattern_byte(pass, a);
        if (!fram_write(0, buf, FRAM_SIZE_BYTES)) {
            printf(" ERROR\n");
            errors++;
            break;
        }
        printf(", verify");
        memset(buf, 0, sizeof buf);
        if (!fram_read(0, buf, FRAM_SIZE_BYTES)) {
            printf(" ERROR\n");
            errors++;
            break;
        }
        int pe = 0;
        for (uint32_t a = 0; a < FRAM_SIZE_BYTES; a++) {
            if (buf[a] != pattern_byte(pass, a)) {
                if (pe < 5)
                    printf("\n    mismatch @0x%04lX: wrote %02X read %02X", (unsigned long)a,
                           pattern_byte(pass, a), buf[a]);
                pe++;
            }
        }
        errors += pe;
        printf(" -> %d error(s)\n", pe);
        aborted = term_check_abort();
    }

    printf("  restoring original content ... ");
    bool restored = fram_write(0, backup, FRAM_SIZE_BYTES) &&
                    fram_read(0, buf, FRAM_SIZE_BYTES) &&
                    memcmp(buf, backup, FRAM_SIZE_BYTES) == 0;
    printf("%s\n", restored ? "ok" : "FAILED");

    int64_t us = absolute_time_diff_us(t0, get_absolute_time());
    printf("Duration: %lld ms%s\nFRAM full test: ", us / 1000, aborted ? " (aborted)" : "");
    term_result(errors == 0 && restored && !aborted);
    printf("\n");
}

static void fram_dump(void)
{
    long addr;
    if (!term_read_number("Start address (e.g. 0x0000): ", &addr))
        return;
    addr &= (FRAM_SIZE_BYTES - 1) & ~0xF;
    uint16_t len = 256;
    if (addr + len > FRAM_SIZE_BYTES)
        len = (uint16_t)(FRAM_SIZE_BYTES - addr);
    if (!fram_read((uint16_t)addr, buf, len)) {
        printf("Read error\n");
        return;
    }
    for (int i = 0; i < len; i += 16) {
        printf("%04lX: ", (unsigned long)(addr + i));
        for (int j = 0; j < 16; j++)
            printf("%02X ", buf[i + j]);
        printf(" ");
        for (int j = 0; j < 16; j++) {
            uint8_t c = buf[i + j];
            putchar(c >= 0x20 && c < 0x7F ? c : '.');
        }
        printf("\n");
    }
}

void test_fram(void)
{
    printf("\n--- FRAM test (FM24CL64B, I2C1 address 0x%02X) ---\n", FRAM_I2C_ADDR);

    if (!i2c_bus_lines_ok(false)) {
        printf("I2C bus lines not idle high - run the I2C test first. ");
        term_result(false);
        printf("\n");
        return;
    }
    i2c_bus_init(400 * 1000);

    if (!fram_present()) {
        printf("No FRAM detected at 0x%02X (not assembled?). ", FRAM_I2C_ADDR);
        term_result(false);
        printf("\n");
        return;
    }
    uint32_t size = fram_detect_size();
    printf("FRAM detected. Size by address aliasing: ");
    if (size == 65536)
        printf("> 32 KiB / unknown");
    else
        printf("%lu bytes", (unsigned long)size);
    printf(" (expected %d) ", FRAM_SIZE_BYTES);
    term_result(size == FRAM_SIZE_BYTES);
    printf("\n");

    for (;;) {
        printf("\nKeys: t = quick test, f = full test, d = hex dump, q/ESC = exit\nfram> ");
        int c = term_getc();
        printf("%c\n", (c >= 0x20 && c < 0x7F) ? c : ' ');
        if (term_exit_key(c))
            break;
        switch (c) {
        case 't': case 'T': {
            printf("Quick test (first and last %d bytes, content preserved) ... ", FRAM_CHUNK);
            bool ok = fram_quick_test(true);
            term_result(ok);
            printf("\n");
            break;
        }
        case 'f': case 'F':
            fram_full_test();
            break;
        case 'd': case 'D':
            fram_dump();
            break;
        default:
            break;
        }
    }
}
