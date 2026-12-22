/**
 ******************************************************************************
 * @file    pdm_sensors.c
 * @brief   Reads the INA238 sensor of every PDM output.
 *
 * All functions here must be called from the main loop, not from interrupts.
 ******************************************************************************
 */

#include "pdm_sensors.h"
#include "pdm_outputs.h"
#include "ina238.h"
#include "i2c.h"  /* hi2c1, MX_I2C1_Init() */
#include "main.h" /* Error_Handler(), HAL */

#include <stdint.h>

/*
 * I2C address of the INA238 that measures each output, written as how that
 * chip's A1 (pin 1) and A0 (pin 2) are wired on the schematic:
 *     INA238_ADDRESS(A1, A0)
 * Index = output number - 1, the same as pdm_outputs (0 = HSide_IN_1).
 * The MCU pin in each comment is the one that switches that output.
 *
 * These values have been verified and checked with the PDM schematic as of Dec. 18, 2026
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

_Static_assert(PDM_SENSORS_PERIOD_MS >= INA238_UPDATE_PERIOD_MS,
               "Sensors are read faster than they produce results: reduce the averaging in ina238.c");

/* I2C1 pins, driven by hand in recover_bus(). Must match i2c.c. */
#define I2C_PINS_PORT GPIOB
#define I2C_SCL_PIN   GPIO_PIN_6
#define I2C_SDA_PIN   GPIO_PIN_7

typedef struct SensorState
{
    bool ready;                 /* configured, and read every period */
    uint8_t failed_reads;       /* in a row */
    uint32_t configured_ms;     /* when INA238_Init() last succeeded */
    uint32_t last_check_ms;     /* last retry or reset check */
    uint32_t error_count;       /* since startup; only for the debugger */
    ina238_status_t last_error; /* only for the debugger */
} sensor_state_t;

static sensor_state_t sensors[PDM_NUM_OUTPUTS];
static uint32_t last_update_ms;


// Private helpers


static ina238_t get_device(uint8_t output)
{
    return (ina238_t){ .hi2c = &hi2c1, .address = sensor_address[output] };
}

static void record_error(uint8_t output, ina238_status_t status)
{
    sensors[output].error_count++;
    sensors[output].last_error = status;
}

/* Check and configure one sensor. On failure it is retried after PDM_SENSORS_RETRY_MS. */
static ina238_status_t configure_sensor(uint8_t output)
{
    sensor_state_t *sensor = &sensors[output];
    const ina238_t dev = get_device(output);
    const ina238_status_t status = INA238_Init(&dev);

    sensor->ready         = (status == INA238_OK);
    sensor->failed_reads  = 0U;
    sensor->last_check_ms = HAL_GetTick();

    if (status == INA238_OK)
    {
        sensor->configured_ms = sensor->last_check_ms;
    }
    else
    {
        record_error(output, status);
    }
    return status;
}

/* Count a failed read. After too many in a row, invalidate the reading and stop
 * reading this sensor until configure_sensor() succeeds again. */
static void handle_failed_read(uint8_t output, ina238_status_t status)
{
    sensor_state_t *sensor = &sensors[output];

    record_error(output, status);
    sensor->failed_reads++;

    if (sensor->failed_reads >= PDM_SENSORS_MAX_FAILED_READS)
    {
        sensor->ready         = false;
        sensor->last_check_ms = HAL_GetTick();
        (void)PDM_Outputs_InvalidateMeasurement(output);
    }
}

/* One period's work for one sensor. */
static ina238_status_t update_sensor(uint8_t output)
{
    sensor_state_t *sensor = &sensors[output];
    const ina238_t dev = get_device(output);
    const uint32_t now = HAL_GetTick();
    const bool check_due = (now - sensor->last_check_ms) >= PDM_SENSORS_RETRY_MS;
    ina238_reading_t reading;
    ina238_status_t status;

    if (!sensor->ready)
    {
        return check_due ? configure_sensor(output) : INA238_OK;
    }

    if (check_due)
    {
        sensor->last_check_ms = now;
        status = INA238_CheckConfig(&dev);

        if (status == INA238_ERR_CONFIG)
        {
            /* The chip has reset, so its current and power are wrongly scaled. */
            record_error(output, status);
            (void)PDM_Outputs_InvalidateMeasurement(output);
            return configure_sensor(output);
        }
        if (status != INA238_OK)
        {
            handle_failed_read(output, status);
            return status;
        }
    }

    /* The first result after configuring is not ready yet. */
    if ((now - sensor->configured_ms) <= INA238_UPDATE_PERIOD_MS)
    {
        return INA238_OK;
    }

    status = INA238_Read(&dev, &reading);
    if (status != INA238_OK)
    {
        handle_failed_read(output, status);
        return status;
    }

    sensor->failed_reads = 0U;
    (void)PDM_Outputs_SetMeasurement(output, reading.voltage, reading.current, reading.power);
    return INA238_OK;
}

/* After a failed transfer: true if the bus itself is stuck. A sensor that is
 * just missing gives only an acknowledge failure (AF), which needs no recovery. */
static bool bus_is_stuck(void)
{
    return (HAL_I2C_GetError(&hi2c1) & ~HAL_I2C_ERROR_AF) != HAL_I2C_ERROR_NONE;
}

/* At least 5 us (half a 100 kHz clock period). */
static void bus_delay(void)
{
    for (volatile uint32_t i = SystemCoreClock / 200000U; i > 0U; i--)
    {
    }
}

/* Free a stuck bus. If the MCU resets in the middle of a read, a sensor can be
 * left holding SDA low, waiting for clocks that never come. Clock SCL by hand
 * until it lets go, send a STOP, then restart the I2C peripheral. */
static void recover_bus(void)
{
    GPIO_InitTypeDef gpio = {0};

    (void)HAL_I2C_DeInit(&hi2c1);

    HAL_GPIO_WritePin(I2C_PINS_PORT, I2C_SCL_PIN | I2C_SDA_PIN, GPIO_PIN_SET);
    gpio.Pin   = I2C_SCL_PIN | I2C_SDA_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_OD;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(I2C_PINS_PORT, &gpio);
    bus_delay();

    /* 9 clocks = 8 data bits + acknowledge, the most a sensor can be waiting for. */
    for (uint8_t i = 0U; (i < 9U) && (HAL_GPIO_ReadPin(I2C_PINS_PORT, I2C_SDA_PIN) == GPIO_PIN_RESET); i++)
    {
        HAL_GPIO_WritePin(I2C_PINS_PORT, I2C_SCL_PIN, GPIO_PIN_RESET);
        bus_delay();
        HAL_GPIO_WritePin(I2C_PINS_PORT, I2C_SCL_PIN, GPIO_PIN_SET);
        bus_delay();
    }

    /* STOP: SDA rises while SCL is high. */
    HAL_GPIO_WritePin(I2C_PINS_PORT, I2C_SCL_PIN, GPIO_PIN_RESET);
    bus_delay();
    HAL_GPIO_WritePin(I2C_PINS_PORT, I2C_SDA_PIN, GPIO_PIN_RESET);
    bus_delay();
    HAL_GPIO_WritePin(I2C_PINS_PORT, I2C_SCL_PIN, GPIO_PIN_SET);
    bus_delay();
    HAL_GPIO_WritePin(I2C_PINS_PORT, I2C_SDA_PIN, GPIO_PIN_SET);
    bus_delay();

    MX_I2C1_Init();
}

// Public functions

void PDM_Sensors_Init(void)
{
    /* A bad address table is a programming error: stop here. */
    if (!PDM_Sensors_AddressesAreValid())
    {
        Error_Handler();
    }

    for (uint8_t i = 0U; i < PDM_NUM_OUTPUTS; i++)
    {
        if ((configure_sensor(i) == INA238_ERR_I2C) && bus_is_stuck())
        {
            /* Likely left over from an MCU reset: free the bus and try once more. */
            recover_bus();
            (void)configure_sensor(i);
        }
    }

    last_update_ms = HAL_GetTick();
}

void PDM_Sensors_Update(void)
{
    const uint32_t now = HAL_GetTick();

    if ((now - last_update_ms) < PDM_SENSORS_PERIOD_MS)
    {
        return;
    }
    last_update_ms = now;

    for (uint8_t i = 0U; i < PDM_NUM_OUTPUTS; i++)
    {
        if ((update_sensor(i) == INA238_ERR_I2C) && bus_is_stuck())
        {
            recover_bus();

            /* Each try on a stuck bus blocks for about 25 ms, so leave the other
             * sensors for the next period. They count as failed, so their old
             * readings do not stay valid if the bus never comes back. */
            for (uint8_t j = (uint8_t)(i + 1U); j < PDM_NUM_OUTPUTS; j++)
            {
                if (sensors[j].ready)
                {
                    handle_failed_read(j, INA238_ERR_I2C);
                }
            }
            break;
        }
    }
}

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
