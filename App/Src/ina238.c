/**
 ******************************************************************************
 * @file    ina238.c
 * @brief   Driver for one ina238 voltage,current, power monitor over I2C.
 *
 *Registers are sent most significant byte first. Addresses are kept in the
 * 7-bit datasheet form; the shift the HAL expects happens only in this file.
 ******************************************************************************
 */

#include "ina238.h"

#include <stdbool.h>
#include <stddef.h>

/* Register addresses (datasheet section 7.6) */
#define REG_CONFIG          0x00U
#define REG_ADC_CONFIG      0x01U
#define REG_SHUNT_CAL       0x02U
#define REG_VBUS            0x05U
#define REG_CURRENT         0x07U
#define REG_POWER           0x08U /* 24bit */
#define REG_MANUFACTURER_ID 0x3EU
#define REG_DEVICE_ID       0x3FU

/* Expected IDs */
#define MANUFACTURER_ID_TI 0x5449U /* "TI" in ASCII */
#define DEVICE_ID_INA238   0x238U  /* DEVICE_ID bits 15-4; bits 3-0 are the revision */

/* CONFIG = 0: ADCRANGE 0 (+-163.84 mV shunt range), no start-up delay. */
#define CONFIG_VALUE 0x0000U

/* ADC_CONFIG fields */
#define ADC_MODE_CONT_SHUNT_BUS 0xBU /* bits 15-12: continuous shunt + bus voltage */
#define ADC_CT_1052US           0x5U /* conversion time code for VBUSCT, VSHCT, VTCT */
#define ADC_AVG_16              0x2U /* bits 2-0: average 16 samples */

/* = 0xBB6A. A new result every 2 x 1052 us x 16 = 33.7 ms (INA238_UPDATE_PERIOD_MS).
 * Temperature is not converted in this mode; VTCT is left at its default. */
#define ADC_CONFIG_VALUE ((ADC_MODE_CONT_SHUNT_BUS << 12) \
                        | (ADC_CT_1052US << 9)            \
                        | (ADC_CT_1052US << 6)            \
                        | (ADC_CT_1052US << 3)            \
                        | ADC_AVG_16)

/* SHUNT_CAL = 819.2e6 x CURRENT_LSB x R_SHUNT (datasheet equation 1, ADCRANGE 0),
 * rounded: 2457.6 -> 2458 for this board. */
#define SHUNT_CAL_EXACT (819.2e6 * (double)INA238_CURRENT_LSB_A * (double)INA238_R_SHUNT_OHM)
#define SHUNT_CAL_VALUE ((uint16_t)(SHUNT_CAL_EXACT + 0.5))

/* SHUNT_CAL is a 15-bit field. (GCC and clang accept a floating-point check
 * here; only -Wpedantic objects.) */
_Static_assert((SHUNT_CAL_EXACT >= 1.0) && (SHUNT_CAL_EXACT < 32767.5),
               "SHUNT_CAL must fit in 15 bits: check INA238_CURRENT_LSB_A and INA238_R_SHUNT_OHM");

/* Conversion factors (datasheet section 8.1.2)*/
#define VBUS_LSB_V  0.003125f                     /* 3.125 mV per bit */
#define POWER_LSB_W (0.2f * INA238_CURRENT_LSB_A) /* 0.2 mW per bit */


// Private helpers


static bool dev_is_valid(const ina238_t *dev)
{
    return (dev != NULL)
        && (dev->hi2c != NULL)
        && (dev->address >= INA238_ADDR_MIN)
        && (dev->address <= INA238_ADDR_MAX);
}

/* The HAL wants the 7-bit address shifted left by one. */
static uint16_t hal_address(const ina238_t *dev)
{
    return (uint16_t)(dev->address << 1);
}

static bool read_bytes(const ina238_t *dev, uint8_t reg, uint8_t *buf, uint16_t len)
{
    return HAL_I2C_Mem_Read(dev->hi2c, hal_address(dev), reg, I2C_MEMADD_SIZE_8BIT,
                            buf, len, INA238_I2C_TIMEOUT_MS) == HAL_OK;
}

static bool read_reg16(const ina238_t *dev, uint8_t reg, uint16_t *value)
{
    uint8_t buf[2];

    if (!read_bytes(dev, reg, buf, sizeof buf))
    {
        return false;
    }

    *value = (uint16_t)(((uint16_t)buf[0] << 8) | buf[1]);
    return true;
}

static bool read_reg24(const ina238_t *dev, uint8_t reg, uint32_t *value)
{
    uint8_t buf[3];

    if (!read_bytes(dev, reg, buf, sizeof buf))
    {
        return false;
    }

    *value = ((uint32_t)buf[0] << 16) | ((uint32_t)buf[1] << 8) | buf[2];
    return true;
}

static bool write_reg16(const ina238_t *dev, uint8_t reg, uint16_t value)
{
    uint8_t buf[2] = { (uint8_t)(value >> 8), (uint8_t)(value & 0xFFU) };

    return HAL_I2C_Mem_Write(dev->hi2c, hal_address(dev), reg, I2C_MEMADD_SIZE_8BIT,
                             buf, sizeof buf, INA238_I2C_TIMEOUT_MS) == HAL_OK;
}

static ina238_status_t check_reg16(const ina238_t *dev, uint8_t reg, uint16_t expected)
{
    uint16_t value;

    if (!read_reg16(dev, reg, &value))
    {
        return INA238_ERR_I2C;
    }

    return (value == expected) ? INA238_OK : INA238_ERR_CONFIG;
}

static ina238_status_t write_and_check(const ina238_t *dev, uint8_t reg, uint16_t value)
{
    if (!write_reg16(dev, reg, value))
    {
        return INA238_ERR_I2C;
    }

    return check_reg16(dev, reg, value);
}

// Public functions

ina238_status_t INA238_Init(const ina238_t *dev)
{
    uint16_t manufacturer_id;
    uint16_t device_id;
    ina238_status_t status;

    if (!dev_is_valid(dev))
    {
        return INA238_ERR_PARAM;
    }

    if (!read_reg16(dev, REG_MANUFACTURER_ID, &manufacturer_id)
        || !read_reg16(dev, REG_DEVICE_ID, &device_id))
    {
        return INA238_ERR_I2C;
    }

    if ((manufacturer_id != MANUFACTURER_ID_TI) || ((device_id >> 4) != DEVICE_ID_INA238))
    {
        return INA238_ERR_ID;
    }

    /* SHUNT_CAL goes in before ADC_CONFIG starts the new conversions, so the
     * first results already use this board's calibration. */
    status = write_and_check(dev, REG_CONFIG, CONFIG_VALUE);
    if (status == INA238_OK)
    {
        status = write_and_check(dev, REG_SHUNT_CAL, SHUNT_CAL_VALUE);
    }
    if (status == INA238_OK)
    {
        status = write_and_check(dev, REG_ADC_CONFIG, ADC_CONFIG_VALUE);
    }
    return status;
}

ina238_status_t INA238_CheckConfig(const ina238_t *dev)
{
    ina238_status_t status;

    if (!dev_is_valid(dev))
    {
        return INA238_ERR_PARAM;
    }

    /* Both values differ from the power-on defaults (SHUNT_CAL 0x1000,
     * ADC_CONFIG 0xFB68), so a chip reset always shows up here. */
    status = check_reg16(dev, REG_SHUNT_CAL, SHUNT_CAL_VALUE);
    if (status == INA238_OK)
    {
        status = check_reg16(dev, REG_ADC_CONFIG, ADC_CONFIG_VALUE);
    }
    return status;
}

ina238_status_t INA238_Read(const ina238_t *dev, ina238_reading_t *out)
{
    uint16_t vbus;
    uint16_t current;
    uint32_t power;

    if (!dev_is_valid(dev) || (out == NULL))
    {
        return INA238_ERR_PARAM;
    }

    if (!read_reg16(dev, REG_VBUS, &vbus)
        || !read_reg16(dev, REG_CURRENT, &current)
        || !read_reg24(dev, REG_POWER, &power))
    {
        return INA238_ERR_I2C;
    }

    /* VBUS and CURRENT are two's complement.*/
    out->voltage = INA238_VoltageFromRaw((int16_t)vbus);
    out->current = INA238_CurrentFromRaw((int16_t)current);
    out->power   = INA238_PowerFromRaw(power);
    return INA238_OK;
}

float INA238_VoltageFromRaw(int16_t vbus)
{
    return (float)vbus * VBUS_LSB_V;
}

float INA238_CurrentFromRaw(int16_t current)
{
    return (float)current * INA238_CURRENT_LSB_A;
}

float INA238_PowerFromRaw(uint32_t power)
{
    return (float)(power & 0xFFFFFFU) * POWER_LSB_W;
}
