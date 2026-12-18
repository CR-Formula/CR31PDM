#ifndef INA238_H
#define INA238_H

/*
 * Driver for one TI INA238 voltage/current/power monitor over I2C.
 * https://www.ti.com/lit/ds/symlink/ina238-q1.pdf
 *
 * This driver knows about a single chip. Which sensor belongs to which PDM
 * output is decided by the caller.
 */

#include <stdint.h>

#include "main.h" /* I2C_HandleTypeDef (STM32 HAL) */

#ifdef __cplusplus
extern "C" {
#endif

// Board values
#define INA238_R_SHUNT_OHM   0.003f // shunt resistor: 3 mOhm
#define INA238_CURRENT_LSB_A 0.001f // 1 mA per bit of CURRENT -> readings up to +-32.767 A

// 7-bit I2C addresses, (datasheet table 7-2).
#define INA238_ADDR_MIN 0x40U
#define INA238_ADDR_MAX 0x4FU

// What an address pin A0,A1 is connected to on the schematic.
// VS is the chip's own supply pin (pin 6), not VBUS.
typedef enum Ina238AddrPin
{
	INA238_PIN_GND = 0,
	INA238_PIN_VS  = 1,
	INA238_PIN_SDA = 2,
	INA238_PIN_SCL = 3,
} ina238_addr_pin_t;

// 7-bit address from how A1 and A0 are wired (A1 first, as in table 7-2).
// Example: INA238_ADDRESS(INA238_PIN_VS, INA238_PIN_GND) is 0x44.
#define INA238_ADDRESS(a1, a0) \
	((uint8_t)(INA238_ADDR_MIN | ((unsigned)(a1) << 2) | (unsigned)(a0)))

// Timeout for each I2C transfer. A missing chip fails at once (no ACK), so this
// only matters on a stuck bus, where the HAL also waits up to 25 ms on its own.
#define INA238_I2C_TIMEOUT_MS 2U

// Time between new averaged results with the settings INA238_Init() writes
// (2 conversions x 1052 us x 16 samples = 33.7 ms). Update it if ADC_CONFIG in
// ina238.c changes. Until the first result is ready after INA238_Init(), the
// result registers still hold old values (zero after power-up).
#define INA238_UPDATE_PERIOD_MS 34U

typedef struct Ina238
{
	I2C_HandleTypeDef *hi2c;
	uint8_t address; // 7-bit address (0x40-0x4F), NOT the shifted 8-bit form
} ina238_t;

typedef enum Ina238Status
{
	INA238_OK = 0,
	INA238_ERR_PARAM,  // NULL pointer, or address outside 0x40-0x4F
	INA238_ERR_I2C,    // no ACK, bus error, or timeout
	INA238_ERR_ID,     // a device answered, but it is not an INA238
	INA238_ERR_CONFIG, // a configuration register does not hold the value written
} ina238_status_t;

typedef struct Ina238Reading
{
	float voltage; // V, at the VBUS pin
	float current; // A, negative when current flows from IN- to IN+
	float power;   // W, never negative
} ina238_reading_t;

// Check that the chip is an INA238, then configure it: continuous shunt and bus
// conversions, 16-sample averaging, and SHUNT_CAL for this board. Every write is
// read back. Safe to call again to retry or to reconfigure after a reset.
ina238_status_t INA238_Init(const ina238_t *dev);

// INA238_OK if the configuration from INA238_Init() is still in place.
// INA238_ERR_CONFIG if it is not (for example the chip lost power and reset);
// call INA238_Init() again in that case.
ina238_status_t INA238_CheckConfig(const ina238_t *dev);

// Read bus voltage, current, and power.
// *out is written only if all three registers were read successfully.
ina238_status_t INA238_Read(const ina238_t *dev, ina238_reading_t *out);

// Convert raw register values to V, A, and W. No I2C involved.
float INA238_VoltageFromRaw(int16_t vbus);
float INA238_CurrentFromRaw(int16_t current);
float INA238_PowerFromRaw(uint32_t power);

#ifdef __cplusplus
}
#endif

#endif // INA238_H
