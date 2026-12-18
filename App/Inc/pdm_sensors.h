#ifndef PDM_SENSORS_H
#define PDM_SENSORS_H

/*
 * Connects the PDM outputs to their INA238 sensors: which sensor (I2C address)
 * measures which output. The table itself is in pdm_sensors.c.
 */

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// true if every output has an address in 0x40-0x4F and no two outputs share one.
// false means the address table in pdm_sensors.c was edited wrongly.
bool PDM_Sensors_AddressesAreValid(void);

#ifdef __cplusplus
}
#endif

#endif // PDM_SENSORS_H
