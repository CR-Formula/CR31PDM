/**
 ******************************************************************************
 * @file    pdm_sensors.c
 * @brief   Which INA238 sensor measures which PDM output.
 ******************************************************************************
 */

#include "pdm_sensors.h"
#include "pdm_outputs.h" /* PDM_NUM_OUTPUTS */
#include "ina238.h"

#include <stdint.h>

/*
 * I2C address of the INA238 that measures each output, written as how that
 * chip's A1 (pin 1) and A0 (pin 2) are wired on the schematic:
 *     INA238_ADDRESS(A1, A0)
 * Index = output number - 1, the same as pdm_outputs (0 = HSide_IN_1).
 * The MCU pin in each comment is the one that switches that output.
 *
 * These values have been verified and checked with the PDM schematic as of 12/18/2026
 */
static const uint8_t sensor_address[PDM_NUM_OUTPUTS] = {
    /*                    A1              A0                                 */
    [0] = INA238_ADDRESS(INA238_PIN_GND, INA238_PIN_GND), /* HSide_IN_1, PB5  */
    [1] = INA238_ADDRESS(INA238_PIN_GND, INA238_PIN_VS),  /* HSide_IN_2, PB4  */
    [2] = INA238_ADDRESS(INA238_PIN_GND, INA238_PIN_SCL), /* HSide_IN_3, PB3  */
    [3] = INA238_ADDRESS(INA238_PIN_VS,  INA238_PIN_GND), /* HSide_IN_4, PD2  */
    [4] = INA238_ADDRESS(INA238_PIN_VS,  INA238_PIN_VS),  /* HSide_IN_5, PC12 */
    [5] = INA238_ADDRESS(INA238_PIN_VS,  INA238_PIN_SCL), /* HSide_IN_6, PC11 */
    [6] = INA238_ADDRESS(INA238_PIN_SCL, INA238_PIN_GND), /* HSide_IN_7, PC10 */
    [7] = INA238_ADDRESS(INA238_PIN_SCL, INA238_PIN_VS),  /* HSide_IN_8, PA15 */
};

// Public functions

bool PDM_Sensors_AddressesAreValid(void)
{
    for (uint8_t i = 0U; i < PDM_NUM_OUTPUTS; i++)
    {
        if ((sensor_address[i] < INA238_ADDR_MIN) || (sensor_address[i] > INA238_ADDR_MAX))
        {
            return false;
        }

        /* Two outputs on one address would read the same sensor. */
        for (uint8_t j = (uint8_t)(i + 1U); j < PDM_NUM_OUTPUTS; j++)
        {
            if (sensor_address[i] == sensor_address[j])
            {
                return false;
            }
        }
    }

    return true;
}
