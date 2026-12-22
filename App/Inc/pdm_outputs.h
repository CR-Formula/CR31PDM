#ifndef PDM_OUTPUTS_H
#define PDM_OUTPUTS_H

#include <float.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Number of monitored outputs.
// Index 0 = HSide_IN_1 ... index 7 = HSide_IN_8 (matches the CAN error frame).
// A #define (not a const variable) because C needs a constant expression for array sizes.
#define PDM_NUM_OUTPUTS 8U

/* "No limit" convention: the widest finite float range. */
#define PDM_RANGE_UNLIMITED { .min = -FLT_MAX, .max = FLT_MAX }

#define PDM_DISABLED_LIMITS { \
	.voltage = PDM_RANGE_UNLIMITED, \
	.current = PDM_RANGE_UNLIMITED, \
	.power   = PDM_RANGE_UNLIMITED, \
	.enabled = false, \
}

// The 32-bit float static_assert lives in pdm_outputs.c.

typedef struct PdmRange
{
	float min; // V, A, or W, according to the containing range
	float max; // V, A, or W, according to the containing range
} pdm_range_t;

typedef struct PdmLimits
{
	pdm_range_t voltage; // V
	pdm_range_t current; // A
	pdm_range_t power;   // W
	bool enabled;        // True when we want to send power.
} pdm_output_limits_t;

typedef struct PdmMeasurement
{
	float voltage;           // V
	float current;           // A
	float power;             // W
	bool valid;              // false until the first reading, and after PDM_Outputs_InvalidateMeasurement()
	uint32_t last_update_ms; // HAL_GetTick() when the reading was stored
} pdm_output_measurement_t;

// load the default limits and clear all measurements. Call once at startup
void PDM_Outputs_Init(void);

// true if min<=value<=max. false for a NULL range or a NaN value
bool PDM_Range_Contains(const pdm_range_t *range, float value);

// true if limits are enabled
bool PDM_Enabled(const pdm_output_limits_t *limits);

// Copy one output's limits / latest measurement into *out.
// Return false if output >= PDM_NUM_OUTPUTS or out is NULL.
bool PDM_Outputs_GetLimits(uint8_t output, pdm_output_limits_t *out);
bool PDM_Outputs_GetMeasurement(uint8_t output, pdm_output_measurement_t *out);

// Store a new reading and mark it valid.
// Return false (and store nothing) if output is out of range or any value is NaN/infinite.
bool PDM_Outputs_SetMeasurement(uint8_t output, float voltage, float current, float power);

// Mark an output's reading as no longer valid, e.g. when its sensor stops responding.
// The last values and last_update_ms are kept for debugging. The next successful
// PDM_Outputs_SetMeasurement() makes the reading valid again.
// Return false if output is out of range.
bool PDM_Outputs_InvalidateMeasurement(uint8_t output);

#ifdef __cplusplus
}
#endif

#endif // PDM_OUTPUTS_H
