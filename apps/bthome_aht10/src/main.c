/*
 * BTHome beacon: temperature and humidity.
 *
 * Advertises battery percentage plus temperature and humidity from the AHT10 /
 * DHT20 on I2C0, re-encoding the advertisement every
 * CONFIG_BTHOME_ADVERTISING_INTERVAL_MS. Configured as "outside".
 */

#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>

#include "bthome.h"
#include "sensors.h"

static bthome_data_array_t bthome_data;

int main() {
  if (bthome_init(&bthome_data) != 0) {
    return 0;
  }

  sensors_init_battery();

  printk("Starting BTHome sensor '%s'\n", CONFIG_BT_DEVICE_NAME);

  /* Start advertising */
  if (bthome_start_advertise(&bthome_data, BTHOME_NO_ENCRYPT_TRIGGER_BASE) !=
      0) {
    return 0;
  }

  for (;;) {
    struct batt_t batt = {0};
    struct sensor_value temperature = {0};
    struct sensor_value humidity = {0};

    uint32_t start = k_uptime_get_32();

    sensors_read_battery(&batt);
    bthome_insert_int(&bthome_data, ID_BATTERY, (int)(batt.percentage * 100));
    // bthome_insert_float(&bthome_data, ID_VOLTAGE, batt.adc_read.voltage);

    if (sensors_read_temperature_humidity_aht10(&temperature, &humidity) == 0) {

      bthome_insert_float(&bthome_data, ID_TEMPERATURE_PRECISE,
                          sensor_value_to_float(&temperature));
      bthome_insert_float(&bthome_data, ID_HUMIDITY_PRECISE,
                          sensor_value_to_float(&humidity));
    }

    printk(
        "[%08d] batt = %3d%% temperature = %2d.%02dC humidity = %2d.%02d%%\n",
        k_uptime_get_32(), (int)(batt.percentage * 100), temperature.val1,
        temperature.val2 / 10000, humidity.val1, humidity.val2 / 10000);

    bthome_update_advertise(&bthome_data);

    /* Signed, and clamped: `stop - start` is unsigned, so subtracting it
     * from the interval underflows to a huge value if the work overran. */
    int32_t elapsed = (int32_t)(k_uptime_get_32() - start);
    int32_t remaining = CONFIG_BTHOME_ADVERTISING_INTERVAL_MS - elapsed;

    if (remaining > 0) {
      k_msleep(remaining);
    }
  }

  return 0;
}