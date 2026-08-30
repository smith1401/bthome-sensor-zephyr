#include "bthome.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <nrfx_clock.h>

K_MUTEX_DEFINE(mtx);

static uint8_t get_data_len(uint8_t id) {
  switch (id) {
  case ID_PACKET:
  case ID_BATTERY:
  case ID_COUNT:
  case ID_HUMIDITY:
  case ID_MOISTURE:
  case ID_UV:
  case STATE_BATTERY_LOW:
  case STATE_BATTERY_CHARGING:
  case STATE_CO:
  case STATE_COLD:
  case STATE_CONNECTIVITY:
  case STATE_DOOR:
  case STATE_GARAGE_DOOR:
  case STATE_GAS_DETECTED:
  case STATE_GENERIC_BOOLEAN:
  case STATE_HEAT:
  case STATE_LIGHT:
  case STATE_LOCK:
  case STATE_MOISTURE:
  case STATE_MOTION:
  case STATE_MOVING:
  case STATE_OCCUPANCY:
  case STATE_OPENING:
  case STATE_PLUG:
  case STATE_POWER_ON:
  case STATE_PRESENCE:
  case STATE_PROBLEM:
  case STATE_RUNNING:
  case STATE_SAFETY:
  case STATE_SMOKE:
  case STATE_SOUND:
  case STATE_TAMPER:
  case STATE_VIBRATION:
  case STATE_WINDOW:
  case EVENT_BUTTON:
    return 1;
    break;
  case ID_DURATION:
  case ID_ENERGY:
  case ID_GAS:
  case ID_ILLUMINANCE:
  case ID_POWER:
  case ID_PRESSURE:
    return 3;
    break;
  case ID_COUNT4:
  case ID_ENERGY4:
  case ID_GAS4:
  case ID_VOLUME:
  case ID_WATER:
    return 4;
    break;
  default:
    return 2;
  }
}

static uint16_t get_data_factor(uint8_t id) {
  switch (id) {
  case ID_DISTANCEM:
  case ID_ROTATION:
  case ID_TEMPERATURE:
  case ID_VOLTAGE1:
  case ID_VOLUME1:
  case ID_UV:
    return 10;
    break;
  case ID_DEWPOINT:
  case ID_HUMIDITY_PRECISE:
  case ID_ILLUMINANCE:
  case ID_MASS:
  case ID_MASSLB:
  case ID_MOISTURE_PRECISE:
  case ID_POWER:
  case ID_PRESSURE:
  case ID_SPD:
  case ID_TEMPERATURE_PRECISE:
    return 100;
    break;
  case ID_CURRENT:
  case ID_DURATION:
  case ID_ENERGY:
  case ID_ENERGY4:
  case ID_GAS:
  case ID_GAS4:
  case ID_VOLTAGE:
  case ID_VOLUME:
  case ID_VOLUMEFR:
  case ID_WATER:
    return 1000;
    break;
  default:
    return 1;
  }
}

/*
 * Finds an existing entry for `id`, or claims a free slot for it.
 * Returns NULL when the table is full.
 */
static bthome_data_t *entry_for(bthome_data_array_t *arr, uint8_t id,
                                uint8_t size) {
  for (int i = 0; i < arr->size; ++i) {
    if (arr->entries[i].id == id) {
      return &arr->entries[i];
    }
  }

  if (arr->size == CONFIG_BTHOME_MAX_ENTRIES) {
    return NULL;
  }

  bthome_data_t *e = &arr->entries[arr->size++];
  e->id = id;
  e->size = size;
  return e;
}

static int compare_by_id(const void *a, const void *b) {
  bthome_data_t *entryA = (bthome_data_t *)a;
  bthome_data_t *entryB = (bthome_data_t *)b;

  return (entryA->id - entryB->id); // Sort in ascending order
}

static void arr_sort_by_id(bthome_data_array_t *arr) {
  qsort(arr->entries, arr->size, sizeof(bthome_data_t), compare_by_id);
}

/*
 * Everything an advertisement has to carry besides the measurements: the
 * flags element, the name element, and the service data element's own
 * header. What is left is all the room the payload has.
 */
#define AD_FLAGS_LEN 3
#define AD_NAME_LEN (2 + (sizeof(CONFIG_BT_DEVICE_NAME) - 1))
#define AD_SVC_HDR_LEN 2
#define BTHOME_PAYLOAD_MAX                                                     \
  (BLE_ADVERT_MAX_LEN - AD_FLAGS_LEN - AD_NAME_LEN - AD_SVC_HDR_LEN)

BUILD_ASSERT(BTHOME_PAYLOAD_MAX > 3,
             "CONFIG_BT_DEVICE_NAME leaves no room for measurements");

static uint8_t service_data[BTHOME_PAYLOAD_MAX];

/* Set by bthome_start_advertise() and reused when the payload is refreshed. */
static uint8_t adv_mode = BTHOME_NO_ENCRYPT_TRIGGER_BASE;

/*
 * Encodes the table into `service_data` and reports the length used. Entries
 * that would not fit are dropped rather than written past the end of the
 * buffer; the payload is small and fixed, so this only bites if far too many
 * measurements were inserted.
 */
static uint8_t *bthome_to_service_data(bthome_data_array_t *arr, size_t *len) {
  // Sort by ID as BTHome protocol requires this
  arr_sort_by_id(arr);

  uint8_t *p = service_data;

  *p++ = BTHOME_UUID1;
  *p++ = BTHOME_UUID2;
  *p++ = adv_mode;

  for (int i = 0; i < arr->size; i++) {
    const size_t used = p - service_data;
    const size_t need = 1 + arr->entries[i].size;

    if (used + need > sizeof(service_data)) {
      printk("BTHome payload full, dropping id 0x%02X\n", arr->entries[i].id);
      continue;
    }

    *p++ = arr->entries[i].id;
    /* value is little-endian on this target, so the low `size` bytes are
     * exactly the encoding BTHome asks for, negative values included. */
    memcpy(p, &arr->entries[i].value, arr->entries[i].size);
    p += arr->entries[i].size;
  }

  *len = p - service_data;
  return service_data;
}

int bthome_init(bthome_data_array_t *arr) {
  int err;

  arr->size = 0;

#ifdef CONFIG_BOARD_NRF51_IBKS105
  /*
   * This board has a 32 MHz HFXO where the nRF51 expects 16 MHz. The radio
   * will not work until the crystal frequency is declared, so it has to
   * happen before bt_enable(). See the README.
   */
  // Write UICR section
  *(uint32_t *)0x10001008 = 0xFFFFFF00;

  // Set the external high frequency clock source to 32 MHz
  NRF_CLOCK->XTALFREQ = 0xFFFFFF00;

  // Start the external high frequency crystal
  NRF_CLOCK->EVENTS_HFCLKSTARTED = 0;
  NRF_CLOCK->TASKS_HFCLKSTART = 1;

  // Wait for the external oscillator to start up
  while (NRF_CLOCK->EVENTS_HFCLKSTARTED == 0) {
  }
#endif

  err = bt_enable(NULL);
  if (err) {
    printk("Bluetooth init failed (err %d)\n", err);
    return err;
  }

  return 0;
}

int bthome_insert_float(bthome_data_array_t *arr, uint8_t id, float value) {
  k_mutex_lock(&mtx, K_FOREVER);

  uint8_t size = get_data_len(id);
  uint16_t factor = get_data_factor(id);

  /* Round rather than truncate: truncation biases every reading toward
   * zero by up to one unit of the last place. */
  float scaled = value * (float)factor;
  int32_t temp = (int32_t)(scaled < 0.0f ? scaled - 0.5f : scaled + 0.5f);

  bthome_data_t *e = entry_for(arr, id, size);
  if (e == NULL) {
    k_mutex_unlock(&mtx);
    printk("BTHome table full, dropping id 0x%02X\n", id);
    return -ENOSPC;
  }
  e->value = temp;

  k_mutex_unlock(&mtx);
  return 0;
}

int bthome_insert_int(bthome_data_array_t *arr, uint8_t id, int value) {
  k_mutex_lock(&mtx, K_FOREVER);

  uint8_t size = get_data_len(id);
  uint16_t factor = get_data_factor(id);

  bthome_data_t *e = entry_for(arr, id, size);
  if (e == NULL) {
    k_mutex_unlock(&mtx);
    printk("BTHome table full, dropping id 0x%02X\n", id);
    return -ENOSPC;
  }
  e->value = (int32_t)value * (int32_t)factor;

  k_mutex_unlock(&mtx);
  return 0;
}

int bthome_insert_button_event(bthome_data_array_t *arr, uint8_t event) {
  k_mutex_lock(&mtx, K_FOREVER);

  bthome_data_t *e = entry_for(arr, EVENT_BUTTON, 1);
  if (e == NULL) {
    k_mutex_unlock(&mtx);
    return -ENOSPC;
  }
  e->value = event;

  k_mutex_unlock(&mtx);
  return 0;
}

int bthome_insert_dimmer_event(bthome_data_array_t *arr, uint8_t direction,
                               uint8_t steps) {
  k_mutex_lock(&mtx, K_FOREVER);

  bthome_data_t *e = entry_for(arr, EVENT_DIMMER, 2);
  if (e == NULL) {
    k_mutex_unlock(&mtx);
    return -ENOSPC;
  }
  e->value = (direction << 8) | steps;

  k_mutex_unlock(&mtx);
  return 0;
}

void bthome_remove(bthome_data_array_t *arr, uint8_t id) {
  k_mutex_lock(&mtx, K_FOREVER);

  // Check for existing id and break if found
  size_t i;
  for (i = 0; i < arr->size; ++i) {
    if (arr->entries[i].id == id)
      break;
  }

  // Check if we did not find the id
  if (i == arr->size) {
    k_mutex_unlock(&mtx);
    return;
  }

  // Shift the remaining entries down over the hole. Stop at size - 1, so we
  // never read entries[size], which is one past the last valid entry.
  for (; i < arr->size - 1; ++i) {
    arr->entries[i] = arr->entries[i + 1];
  }

  --arr->size;

  k_mutex_unlock(&mtx);
}

void bthome_debug_print(bthome_data_array_t *arr) {
  k_mutex_lock(&mtx, K_FOREVER);

  printk("---- BTHOME DATA ----\r\n");
  for (int i = 0; i < arr->size; i++) {
    printk("Id: 0x%02X, Value: %d\n", arr->entries[i].id,
           arr->entries[i].value);
  }
  printk("---------------------\r\n");

  k_mutex_unlock(&mtx);
}

static struct bt_data ad_flags =
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR);

static void dump_payload(bthome_data_array_t *arr, const uint8_t *data,
                         size_t len) {
#ifdef CONFIG_BTHOME_DEBUG_DUMP
  for (size_t i = 0; i < len; i++) {
    if (i % 16 == 0) {
      printk("\n");
    }
    printk("%02X ", data[i]);
  }
  printk("\n");
  bthome_debug_print(arr);
#else
  ARG_UNUSED(arr);
  ARG_UNUSED(data);
  ARG_UNUSED(len);
#endif
}

int bthome_start_advertise(bthome_data_array_t *arr, uint8_t bthome_mode) {
  k_mutex_lock(&mtx, K_FOREVER);

  int err;
  size_t len = 0;

  adv_mode = bthome_mode;

  uint8_t *data = bthome_to_service_data(arr, &len);
  dump_payload(arr, data, len);

  struct bt_data ad[] = {
      ad_flags,
      BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME,
              sizeof(CONFIG_BT_DEVICE_NAME) - 1),
      BT_DATA(BT_DATA_SVC_DATA16, data, len)};

  /* Kconfig already constrains the interval to 20 ms .. 10.24 s, so these
   * cannot land outside what bt_le_adv_start() will accept. */
  const uint32_t interval = BTHOME_ADV_UNITS(CONFIG_BTHOME_ADV_INTERVAL_MS);

  err = bt_le_adv_start(ADV_PARAM_BTHOME(interval, interval), ad,
                        ARRAY_SIZE(ad), NULL, 0);
  if (err == -EALREADY) {
    /* Already advertising: just refresh what it is sending. */
    err = bt_le_adv_update_data(ad, ARRAY_SIZE(ad), NULL, 0);
  }
  if (err) {
    printk("Advertising failed to start (err %d)\n", err);
  }

  k_mutex_unlock(&mtx);
  return err;
}

int bthome_update_advertise(bthome_data_array_t *arr) {
  k_mutex_lock(&mtx, K_FOREVER);

  int err;
  size_t len = 0;

  uint8_t *data = bthome_to_service_data(arr, &len);
  dump_payload(arr, data, len);

  struct bt_data ad[] = {
      ad_flags,
      BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME,
              sizeof(CONFIG_BT_DEVICE_NAME) - 1),
      BT_DATA(BT_DATA_SVC_DATA16, data, len)};

  err = bt_le_adv_update_data(ad, ARRAY_SIZE(ad), NULL, 0);
  if (err) {
    printk("Advertising update failed (err %d)\n", err);
  }

  k_mutex_unlock(&mtx);
  return err;
}

int bthome_stop_advertise(void) {
  k_mutex_lock(&mtx, K_FOREVER);

  int err = bt_le_adv_stop();
  if (err && err != -EALREADY) {
    printk("Advertising failed to stop (err %d)\n", err);
  }

  k_mutex_unlock(&mtx);
  return err;
}
