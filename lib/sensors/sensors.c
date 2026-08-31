#include "sensors.h"

#if CONFIG_W1
#include <zephyr/drivers/sensor/w1_sensor.h>
#endif

/* BATTERY */
static const struct adc_dt_spec adc_batt_spec =
    ADC_DT_SPEC_GET_BY_IDX(DT_PATH(zephyr_user), 0);

// Shared buffer and adc_sequence.
static int16_t buf;
static struct adc_sequence sequence = {
    .buffer = &buf,
    .buffer_size = sizeof(buf),
};

static int read_adc_spec(const struct adc_dt_spec *spec, adc_read_t *out) {
  adc_sequence_init_dt(spec, &sequence);

  adc_read(spec->dev, &sequence);

  int32_t val_mv = buf;
  adc_raw_to_millivolts_dt(spec, &val_mv);
  val_mv = MAX(0, val_mv);

  out->raw = buf;
  out->millivolts = val_mv;
  out->voltage = val_mv / 1000.0f;
  return 0;
}

int sensors_init_battery() {
  int err;

  err = adc_channel_setup_dt(&adc_batt_spec);

  if (err < 0) {
    printk("Failed to setup ADC for battery (%d)\n", err);
  }

  return 0;
}

void sensors_read_battery(struct batt_t *out) {
  read_adc_spec(&adc_batt_spec, &out->adc_read);

  // Must be sorted by .vh.
  static const batt_disch_linear_section_t sections[] = {
      {.vh = 3.00f, .vl = 2.90f, .ph = 1.00f, .pl = 0.42f},
      {.vh = 2.90f, .vl = 2.74f, .ph = 0.42f, .pl = 0.18f},
      {.vh = 2.74f, .vl = 2.44f, .ph = 0.18f, .pl = 0.06f},
      {.vh = 2.44f, .vl = 2.01f, .ph = 0.06f, .pl = 0.00f},
  };

  const float v = out->adc_read.voltage;

  if (v > sections[0].vh) {
    out->percentage = 1.0f;
    return;
  }
  for (int i = 0; i < ARRAY_SIZE(sections); i++) {
    const batt_disch_linear_section_t *s = &sections[i];
    if (v > s->vl) {
      out->percentage =
          s->pl + (v - s->vl) * ((s->ph - s->pl) / (s->vh - s->vl));
      return;
    }
  }
  out->percentage = 0.0f;
  return;
}
/* BATTERY */

/* ENERGY */

static struct k_work energy_pulse_work;
static struct gpio_callback energy_isr_cb;
static energy_pulse_callback_t energy_user_cb = NULL;

static struct gpio_dt_spec energy_pd =
    GPIO_DT_SPEC_GET(DT_NODELABEL(energy_pd), gpios);

static void energy_pulse_isr(const struct device *dev, struct gpio_callback *cb,
                             uint32_t pins) {
  k_work_submit(&energy_pulse_work);
}

static void energy_pulse_cb(struct k_work *work) {
  int button_state = gpio_pin_get_dt(&energy_pd);

  if (button_state > 0) {
    energy_user_cb();
  }
}

int sensors_init_energy(energy_pulse_callback_t cb) {
  device_is_ready(energy_pd.port);
  gpio_pin_configure_dt(&energy_pd, GPIO_INPUT | energy_pd.dt_flags);

  k_work_init(&energy_pulse_work, energy_pulse_cb);
  // EDGE interrupts seem to consume more power than LEVEL ones.
  // For GPIO_INT_EDGE_BOTH: 16 uA idle.
  // For GPIO_INT_LEVEL_ACTIVE: 3 uA idle.
  // Related issue:
  // https://github.com/zephyrproject-rtos/zephyr/issues/28499
  // Apparently sense-edge-mask brings the power consumption down to
  // 3 uA for EDGE interrupts too.
  gpio_pin_interrupt_configure_dt(&energy_pd, GPIO_INT_EDGE_FALLING);
  gpio_init_callback(&energy_isr_cb, energy_pulse_isr, BIT(energy_pd.pin));
  gpio_add_callback(energy_pd.port, &energy_isr_cb);

  energy_user_cb = cb;

  return 0;
}
/* ENERGY */

/* TEMPERATURE INTERNAL */
static const struct device *const temp_sensor_internal =
    DEVICE_DT_GET_ANY(nordic_nrf_temp);

int sensors_read_temperature_internal(struct sensor_value *value) {
  int err;

  /* Fetch temperature data from the sensor */
  err = sensor_sample_fetch(temp_sensor_internal);
  if (err < 0) {
    printk("Failed to fetch temperature sample (%d)\n", err);
    goto ret;
  }

  /* Get the temperature value */
  err = sensor_channel_get(temp_sensor_internal, SENSOR_CHAN_DIE_TEMP, value);
  if (err < 0) {
    printk("Failed to get temperature channel value (%d)\n", err);
    goto ret;
  }

ret:
  return err;
}
/* TEMPERATURE INTERNAL */

#if CONFIG_W1
/* TEMPERATURE DS18B20 */
static const struct device *const temp_sensor_ds18b20 =
    DEVICE_DT_GET_ANY(maxim_ds18b20);
    // DEVICE_DT_GET_ANY(DT_ALIAS(ds18));

/* The 1-Wire rail is switched, so the sensor draws nothing between reads. The
 * DS18B20 driver has no PM device of its own, so we drive the regulator here.
 * Boards without ds18b20_pwr just leave the sensor permanently powered. */
#if defined(CONFIG_REGULATOR) &&                                               \
    DT_NODE_HAS_STATUS(DT_NODELABEL(ds18b20_pwr), okay)
static const struct device *const ds18b20_pwr =
    DEVICE_DT_GET(DT_NODELABEL(ds18b20_pwr));
#else
static const struct device *const ds18b20_pwr = NULL;
#endif

int sensors_read_temperature_ds18b20(struct sensor_value *value) {
  int err = 0;

  /* Power the bus up. regulator_enable() waits out startup-delay-us. */
  if (ds18b20_pwr != NULL) {
    err = regulator_enable(ds18b20_pwr);
    if (err < 0) {
      printk("Failed to enable DS18B20 supply (%d)\n", err);
      return err;
    }
  }

  /* Force the driver to reconfigure the sensor on every reading.
   *
   * The DS18B20's scratchpad is volatile and the driver only configures the
   * part once: ds18b20_sample_fetch() guards ds18b20_configure() behind a
   * lazy_loaded flag that is set on the first fetch and never cleared. Because
   * this function cuts the rail after every reading, and because the driver
   * never issues COPY SCRATCHPAD to persist what it wrote, the sensor comes
   * back up on its EEPROM default of 12 bits each time while the driver goes on
   * waiting out whatever `resolution` says in devicetree. At 10 bits that would
   * be 188 ms against a conversion that really takes 750 ms, and the scratchpad
   * read would land mid-conversion.
   *
   * This is latent rather than observed: the probe currently fitted to this
   * board is a counterfeit that refuses resolution changes outright, so it is
   * pinned to 12 bits (see apps/bthome_ds18b20/boards/nrf51_ibks105.overlay)
   * and the wait happens to match. Fit a part that honours the config register
   * and lower the resolution, and this becomes a real fault.
   *
   * Writing SENSOR_ATTR_W1_ROM is the only public way to clear that flag. A
   * zero ROM is what ds18b20_init() itself starts from, and on a single-drop
   * bus ds18b20_configure() reads the real one back off the wire, so the cost
   * is one extra reset plus read-ROM per reading. */
  struct sensor_value rom = {0};

  err = sensor_attr_set(temp_sensor_ds18b20, SENSOR_CHAN_ALL,
                        (enum sensor_attribute)SENSOR_ATTR_W1_ROM, &rom);
  if (err < 0) {
    printk("Failed to reset DS18B20 configuration (%d)\n", err);
    goto ret;
  }

  /* Fetch temperature data from the sensor */
  err = sensor_sample_fetch(temp_sensor_ds18b20);
  if (err < 0) {
    printk("Failed to fetch temperature sample (%d)\n", err);
    goto ret;
  }

  /* Get the temperature value */
  err =
      sensor_channel_get(temp_sensor_ds18b20, SENSOR_CHAN_AMBIENT_TEMP, value);
  if (err < 0) {
    printk("Failed to get temperature channel value (%d)\n", err);
    goto ret;
  }

ret:
  if (ds18b20_pwr != NULL) {
    int pwr_err = regulator_disable(ds18b20_pwr);
    if (pwr_err < 0) {
      printk("Failed to disable DS18B20 supply (%d)\n", pwr_err);
      /* Don't mask a reading error we already have. */
      if (err == 0) {
        err = pwr_err;
      }
    }
  }
  return err;
}
/* TEMPERATURE DS18B20 */
#endif

#if CONFIG_I2C
/* TEMPERATURE AND HUMIDITY AHT10 */
static const struct device *const sensor_aht10 =
    DEVICE_DT_GET_ANY(aosong_dht20);

int sensors_read_temperature_humidity_aht10(struct sensor_value *temperature,
                                            struct sensor_value *humidity) {
  int err = 0;

  /* Fetch temperature data from the sensor */
  err = sensor_sample_fetch(sensor_aht10);
  if (err < 0) {
    printk("Failed to fetch temperature/humidity sample (%d)\n", err);
    goto ret;
  }

  /* Get the temperature value */
  err = sensor_channel_get(sensor_aht10, SENSOR_CHAN_AMBIENT_TEMP, temperature);
  if (err < 0) {
    printk("Failed to get temperature channel value (%d)\n", err);
    goto ret;
  }

  /* Get the humidity value */
  err = sensor_channel_get(sensor_aht10, SENSOR_CHAN_HUMIDITY, humidity);
  if (err < 0) {
    printk("Failed to get humdity channel value (%d)\n", err);
    goto ret;
  }

ret:
  return err;
}

/* TEMPERATURE AND PRESSURE BMP280 */
static const struct device *const sensor_bmp280 =
    DEVICE_DT_GET_ANY(bosch_bme280);

int sensors_read_temperature_pressure_bmp280(struct sensor_value *temperature,
                                            struct sensor_value *pressure) {
  int err = 0;

  /* Fetch temperature data from the sensor */
  err = sensor_sample_fetch(sensor_bmp280);
  if (err < 0) {
    printk("Failed to fetch temperature/pressure sample (%d)\n", err);
    goto ret;
  }

  /* Get the temperature value */
  err = sensor_channel_get(sensor_bmp280, SENSOR_CHAN_AMBIENT_TEMP, temperature);
  if (err < 0) {
    printk("Failed to get temperature channel value (%d)\n", err);
    goto ret;
  }

  /* Get the pressure value */
  err = sensor_channel_get(sensor_bmp280, SENSOR_CHAN_PRESS, pressure);
  if (err < 0) {
    printk("Failed to get pressure channel value (%d)\n", err);
    goto ret;
  }

ret:
  return err;
}

/* LIGHT BH1750 */
static const struct device *const sensor_bh1750 =
    DEVICE_DT_GET_ANY(rohm_bh1750);

int sensors_read_light_bh1750(struct sensor_value *light) {
  int err = 0;

  /* Fetch light data from the sensor */
  err = sensor_sample_fetch(sensor_bh1750);
  if (err < 0) {
    printk("Failed to fetch light sample (%d)\n", err);
    goto ret;
  }

  /* Get the light value */
  err = sensor_channel_get(sensor_bh1750, SENSOR_CHAN_LIGHT, light);
  if (err < 0) {
    printk("Failed to get light channel value (%d)\n", err);
    goto ret;
  }

  ret:
    return err;
}
#endif