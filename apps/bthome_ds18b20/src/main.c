/*
 * BTHome beacon: 1-Wire probe temperature.
 *
 * Advertises battery percentage plus temperature from a DS18B20 on the 1-Wire
 * bus. Intended for a remote probe on a long lead, so the advertising interval
 * is a minute rather than ten seconds. Configured as "boiler".
 *
 * The 1-Wire rail is switched (see ds18b20_pwr in the board devicetree), so the
 * probe only draws current during a conversion.
 */

#include <zephyr/kernel.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/gpio.h>

#include "bthome.h"
#include "sensors.h"

int main()
{
    static bthome_data_array_t bthome_data;

    if (bthome_init(&bthome_data) != 0)
    {
        return 0;
    }

    sensors_init_battery();

    printk("Starting BTHome sensor '%s'\n", CONFIG_BT_DEVICE_NAME);

    for (;;)
    {
        struct batt_t batt = {0};
        struct sensor_value temp_ds18b20 = {0};

        uint32_t start = k_uptime_get_32();

        /* Battery first, while the 1-Wire rail is still off: that is the
         * quiescent load the discharge curve in sensors.c was fitted to. */
        sensors_read_battery(&batt);
        bthome_insert_int(&bthome_data, ID_BATTERY, (int)(batt.percentage * 100));

        if (sensors_read_temperature_ds18b20(&temp_ds18b20) == 0)
        {
            bthome_insert_float(&bthome_data, ID_TEMPERATURE_PRECISE, sensor_value_to_float(&temp_ds18b20));
        }

        printk("[%08d] batt = %3d%% temp_ds18b20 = %2d.%02dC\n",
               k_uptime_get_32(),
               (int)(batt.percentage * 100),
               temp_ds18b20.val1, temp_ds18b20.val2 / 10000);

        /* Advertise a short burst and then go quiet. BLE cannot express a
         * one-minute advertising interval -- the core caps it at 10.24 s --
         * so the gap between readings is ours to keep, not the radio's. */
        if (bthome_start_advertise(&bthome_data, BTHOME_NO_ENCRYPT_TRIGGER_BASE) == 0)
        {
            k_msleep(CONFIG_BTHOME_ADV_BURST_MS);
            bthome_stop_advertise();
        }

        /* Signed, and clamped: `stop - start` is unsigned, so subtracting it
         * from the interval underflows to a huge value if the work overran. */
        int32_t elapsed = (int32_t)(k_uptime_get_32() - start);
        int32_t remaining = CONFIG_BTHOME_ADVERTISING_INTERVAL_MS - elapsed;

        if (remaining > 0)
        {
            k_msleep(remaining);
        }
    }

    return 0;
}
