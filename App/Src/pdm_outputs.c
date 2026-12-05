/**
 ******************************************************************************
 * @file    pdm_outputs.c
 * @brief   Storage for per-output limits (min/max) and live measurements.
 *
 * For each of the PDM_NUM_OUTPUTS outputs this module holds:
 *   - a working copy of the voltage/current/power limits (RAM), initialised
 *     from a const table of defaults (flash), and
 *   - the most recent voltage/current/power measurement.
 *
 * All values are 32-bit floats in base SI units
 ******************************************************************************
 */

#include "pdm_outputs.h"
#include "main.h"   /* Error_Handler(), HAL_GetTick() */

#include <float.h>
#include <math.h>
#include <stddef.h>

/* The task requires 32-bit floats; fail the build if that ever stops being true. */
_Static_assert(sizeof(float) == 4U, "PDM requires float to be 32-bit");

/* "No limit" convention: the widest finite float range. */
#define PDM_RANGE_UNLIMITED { .min = -FLT_MAX, .max = FLT_MAX }

/*
 * Default limits for every output, stored in flash.
 * Replace every PDM_RANGE_UNLIMITED below with the real limits for that
 *       output.
 */
static const pdm_output_limits_t default_limits[PDM_NUM_OUTPUTS] = {
    [0] = { /* HSide_IN_1 */
        .voltage = PDM_RANGE_UNLIMITED,  // V
        .current = PDM_RANGE_UNLIMITED,  // A
        .power   = PDM_RANGE_UNLIMITED,  // W
    },
    [1] = { /* HSide_IN_2 */
        .voltage = PDM_RANGE_UNLIMITED,  // V
        .current = PDM_RANGE_UNLIMITED,  // A
        .power   = PDM_RANGE_UNLIMITED,  // W
    },
    [2] = { /* HSide_IN_3 */
        .voltage = PDM_RANGE_UNLIMITED,  // V
        .current = PDM_RANGE_UNLIMITED,  // A
        .power   = PDM_RANGE_UNLIMITED,  // W
    },
    [3] = { /* HSide_IN_4 */
        .voltage = PDM_RANGE_UNLIMITED,  // V
        .current = PDM_RANGE_UNLIMITED,  // A
        .power   = PDM_RANGE_UNLIMITED,  // W
    },
    [4] = { /* HSide_IN_5 */
        .voltage = PDM_RANGE_UNLIMITED,  // V
        .current = PDM_RANGE_UNLIMITED,  // A
        .power   = PDM_RANGE_UNLIMITED,  // W
    },
    [5] = { /* HSide_IN_6 */
        .voltage = PDM_RANGE_UNLIMITED,  // V
        .current = PDM_RANGE_UNLIMITED,  // A
        .power   = PDM_RANGE_UNLIMITED,  // W
    },
    [6] = { /* HSide_IN_7 */
        .voltage = PDM_RANGE_UNLIMITED,  // V
        .current = PDM_RANGE_UNLIMITED,  // A
        .power   = PDM_RANGE_UNLIMITED,  // W
    },
    [7] = { /* HSide_IN_8 */
        .voltage = PDM_RANGE_UNLIMITED,  // V
        .current = PDM_RANGE_UNLIMITED,  // A
        .power   = PDM_RANGE_UNLIMITED,  // W
    },
};

/* Working copy of the limits (RAM), so they can be changed at runtime later. */
static pdm_output_limits_t limits[PDM_NUM_OUTPUTS];

/* Most recent measurement for each output. */
static pdm_output_measurement_t measurements[PDM_NUM_OUTPUTS];


// Private helpers


/* A range is valid if min <= max. This is also false if either bound is NaN. */
static bool range_is_valid(const pdm_range_t *range)
{
    return range->min <= range->max;
}

static bool limits_are_valid(const pdm_output_limits_t *output_limits)
{
    return range_is_valid(&output_limits->voltage)
        && range_is_valid(&output_limits->current)
        && range_is_valid(&output_limits->power);
}

static bool output_index_is_valid(uint8_t output)
{
    return output < PDM_NUM_OUTPUTS;
}

// Public functions

void PDM_Outputs_Init(void)
{
    for (uint8_t i = 0U; i < PDM_NUM_OUTPUTS; i++)
    {
        /* A bad default table is a programming error: stop here. */
        if (!limits_are_valid(&default_limits[i]))
        {
            Error_Handler();
        }

        limits[i] = default_limits[i];

        /* Readings stay invalid until the first sensor read, so the zeros
         * here never trip an under-voltage limit. */
        measurements[i].voltage        = 0.0f;
        measurements[i].current        = 0.0f;
        measurements[i].power          = 0.0f;
        measurements[i].valid          = false;
        measurements[i].last_update_ms = 0U;
    }
}

bool PDM_Range_Contains(const pdm_range_t *range, float value)
{
    /* A NaN value compares false, so it counts as out of range. */
    return (range != NULL)
        && (value >= range->min)
        && (value <= range->max);
}

bool PDM_Outputs_GetLimits(uint8_t output, pdm_output_limits_t *out)
{
    if (!output_index_is_valid(output) || (out == NULL))
    {
        return false;
    }

    *out = limits[output];
    return true;
}

bool PDM_Outputs_GetMeasurement(uint8_t output, pdm_output_measurement_t *out)
{
    if (!output_index_is_valid(output) || (out == NULL))
    {
        return false;
    }

    *out = measurements[output];
    return true;
}

bool PDM_Outputs_SetMeasurement(uint8_t output, float voltage, float current, float power)
{
    if (!output_index_is_valid(output))
    {
        return false;
    }

    /* Reject garbage readings (NaN or infinity) rather than storing them. */
    if (!isfinite(voltage) || !isfinite(current) || !isfinite(power))
    {
        return false;
    }

    measurements[output].voltage        = voltage;
    measurements[output].current        = current;
    measurements[output].power          = power;
    measurements[output].valid          = true;
    measurements[output].last_update_ms = HAL_GetTick();
    return true;
}
