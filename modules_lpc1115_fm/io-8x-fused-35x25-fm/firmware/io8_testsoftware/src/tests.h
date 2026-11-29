/*
 * Test entry points (each runs until the user exits with q / ESC).
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

// prog.c - Prog button / Prog LED on GPIO2 (shared pin)
void prog_init(void);
void prog_led(bool on);
bool prog_led_state(void);
bool prog_button_pressed(void);   // raw (not debounced)
void test_prog(void);

// test_io.c
void io_init_inputs(void);
uint8_t io_read_all(void);        // bit n = IN(n+1)
void test_io_input(void);
void test_io_output(void);

// test_i2c.c
void i2c_bus_init(uint32_t baud);
bool i2c_bus_lines_ok(bool verbose);
int  i2c_scan(bool verbose);      // returns number of devices found
bool i2c_probe(uint8_t addr);
void test_i2c(void);

// test_sensors.c - SHT4x, SGP4x, BME68x (sensor breakout board)
bool sensor_probe(uint8_t addr);            // command based presence check
const char *sensor_name(uint8_t addr);      // NULL if not a known sensor address
int  sensors_identify(bool verbose, int *n_found);  // returns number OK
bool sgp4x_heater_off(void);                 // true if an SGP4x answered
void test_sht4x(void);
void test_sgp4x(void);
void test_bme68x(void);

// test_fram.c
bool fram_present(void);
bool fram_quick_test(bool verbose);
void test_fram(void);

// test_uart.c
bool uart_loopback_test(bool verbose);
void test_uart(void);

// test_knx.c
float knx_bus_v_pin(void);
void  knx_init(void);
void  test_knx(void);

// selftest.c
void run_selftest(void);
