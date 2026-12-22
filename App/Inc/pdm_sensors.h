#ifndef PDM_SENSORS_H
#define PDM_SENSORS_H

/*
 * Reads the INA238 sensor of every PDM output and stores the results in
 * pdm_outputs. The table of which sensor (I2C address) measures which output
 * is in pdm_sensors.c.
 */

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// How often every sensor is read. Keep it at or above INA238_UPDATE_PERIOD_MS,
// otherwise the same result is read more than once.
#define PDM_SENSORS_PERIOD_MS 10U

// A reading is marked invalid after this many failed reads in a row.
#define PDM_SENSORS_MAX_FAILED_READS 4U

// How often a sensor that is not responding is retried, and how often a working
// one is checked for having reset (which loses its calibration).
#define PDM_SENSORS_RETRY_MS 500U

// Configure all sensors. Call once at startup, after MX_I2C1_Init() and
// PDM_Outputs_Init(). A sensor that does not respond is retried by
// PDM_Sensors_Update(). Calls Error_Handler() if the address table is invalid.
void PDM_Sensors_Init(void);

// Read all sensors and store the results, once every PDM_SENSORS_PERIOD_MS.
// Call on every pass of the main loop; it returns at once if a read is not due.
void PDM_Sensors_Update(void);

// true if every output has an address in 0x40-0x4F and no two outputs share one.
// false means the address table in pdm_sensors.c was edited wrongly.
bool PDM_Sensors_AddressesAreValid(void);

#ifdef __cplusplus
}
#endif

#endif // PDM_SENSORS_H
