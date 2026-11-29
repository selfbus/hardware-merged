/*
 * Pin definitions of the Selfbus IO-8x fused 35x25 FM (RP2354A).
 * Source: KiCad netlist (io-8x-fused-35x25-fm_v1.9-Obsolete/ and io-8x-fused-35x25-fm_v2.0/
 * have identical MCU pin mapping).
 */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "pico.h"

// Board version is derived from the RP2350 stepping:
//   rev A2      -> first IO8 board for RP2354 with an add-on input circuit (V1.9-RP2354):
//                  INx -> ferrite -> PTC -> 1k -> node (3V3 zener DDZ9684 to GND)
//                      -> 100R -> GPIO, 8k2 pull-down at the GPIO
//   rev A3/A4.. -> V2.0: INx -> PTC -> 10k + TVS to GND -> BAT46W (cathode to INx)
//                      -> 150R -> GPIO, 100k pull-up to +3V3
static inline bool board_is_v1(void)
{
    return rp2350_chip_version() <= 2;
}

static inline const char *board_version_str(void)
{
    return board_is_v1() ? "V1.9-RP2354" : "V2.0";
}

#define BOARD_NAME          "Selfbus IO-8x fused 35x25 FM"
#define BOARD_MCU           "RP2354A"

// Prog button + Prog LED (shared, active low)
//   LED1: anode -> R16 1k -> +3V3, cathode -> GPIO2
//   JP8 (PROG) / button: GPIO2 -> GND
#define PIN_PROG            2

// Debug UART (JP6 "DBG"), UART1
#define PIN_DBG_TXD         4   // JP6 pin 1
#define PIN_DBG_RXD         5   // JP6 pin 2

// Terminal UART (JP7 "SWD/ISP"), UART0 - see boards/selfbus_io8_rp2354.h
#define PIN_ISP_TXD         16  // JP7 pin 5
#define PIN_ISP_RXD         17  // JP7 pin 3
#define PIN_ISP_EN          23  // JP7 pin 7 (via R24 1k)

// I2C1 (FRAM U1, JP1 WR-WTB, JP5)
#define PIN_SDA             18
#define PIN_SCL             19
#define FRAM_I2C_ADDR       0x50  // FM24CL64B, A0..A2 = GND
#define FRAM_SIZE_BYTES     8192

// KNX transceiver connector (JP3 "EIB")
#define PIN_EIB_OUT         24  // JP3 pin 1
#define PIN_BUS_V           29  // JP3 pin 2, ADC3
#define BUS_V_ADC_INPUT     3
#define PIN_EIB_IN          25  // JP3 pin 3

// IO channels, ordered by connector X3 (Micro-MaTch 10)
//   X3.1 = GND, X3.2 = +3V3 fused, X3.3..X3.10 = IN1..IN8
// NOTE: according to the netlist, IO6/IO7 are crossed:
//   IO6 (GPIO20) -> IN7 / X3.9,  IO7 (GPIO6) -> IN6 / X3.8
typedef struct {
    uint8_t     gpio;       // RP2354 GPIO
    const char *net;        // MCU-side net name in the schematic
    uint8_t     x3_pin;     // pin on X3
    int8_t      adc;        // ADC input (-1 = none)
} io_channel_t;

#define IO_CHANNELS 8
extern const io_channel_t io_ch[IO_CHANNELS];

// ADC reference = ADC_AVDD = +3V3 rail (no internal reference on RP2350).
// Can be set to the measured 3V3 value in the calibration menu (RAM only).
extern float g_adc_vref;
extern float g_temp_offset;
static inline float adc_raw_to_volts(float raw)
{
    return raw * g_adc_vref / 4096.0f;
}
