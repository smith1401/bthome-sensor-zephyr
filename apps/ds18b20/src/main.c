/*
 * Copyright (c) 2022 Caspar Friedrich <c.s.w.friedrich@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * 1-Wire bus bring-up.
 *
 * Enumerates the ROM codes present on the bus and prints family and serial for
 * each, then polls temperature in a tight loop. Run this first when a DS18B20
 * is not showing up: no devices found points at wiring, the pull-up, or the
 * switched rail rather than at the sensor.
 */

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/regulator.h>
#include <zephyr/drivers/w1.h>
#include <zephyr/drivers/sensor.h>
#include "sensors.h"

#define DS18B20_CMD_READ_SCRATCHPAD  0xBE
#define DS18B20_CMD_WRITE_SCRATCHPAD 0x4E

/* Config register bits 6:5 hold the resolution, as (bits - 9) << 5. */
#define DS18B20_RESOLUTION_MASK 0x60
#define DS18B20_RESOLUTION_BITS(cfg) ((((cfg) & DS18B20_RESOLUTION_MASK) >> 5) + 9)

/*
 * Dump the raw scratchpad, then try to write a resolution and read it back.
 *
 * The Zephyr driver reports every one of these failures as a bare -EIO, which
 * is not enough to tell a bus problem from a part that will not accept the
 * config register. ds18b20_write_scratchpad() writes the register, reads it
 * straight back and returns -EIO when the resolution bits differ, so a part
 * that silently ignores the write fails identically to a miswired bus. This
 * prints the bytes so the two can be told apart.
 */
static void ds18b20_probe_resolution(const struct device *bus, uint8_t want_bits)
{
	struct w1_slave_config cfg = {0};
	uint8_t sp[9];
	uint8_t cmd = DS18B20_CMD_READ_SCRATCHPAD;
	int ret;

	ret = w1_write_read(bus, &cfg, &cmd, 1, sp, sizeof(sp));
	if (ret != 0) {
		printk("scratchpad read failed (%d)\n", ret);
		return;
	}

	printk("scratchpad:");
	for (int i = 0; i < (int)sizeof(sp); i++) {
		printk(" %02x", sp[i]);
	}
	printk("\n  crc %s, config 0x%02x -> %d bit\n",
	       (w1_crc8(sp, sizeof(sp) - 1) == sp[8]) ? "ok" : "BAD",
	       sp[4], DS18B20_RESOLUTION_BITS(sp[4]));

	/* Write the wanted resolution, and a marker into the high alarm byte.
	 * TH is volatile until a COPY SCRATCHPAD, which is never issued here, so
	 * this is harmless -- and it separates a part that ignores the config
	 * register alone from one that ignores WRITE SCRATCHPAD altogether. */
	uint8_t want_th = (uint8_t)(sp[2] ^ 0x55);
	uint8_t wr[4] = {
		DS18B20_CMD_WRITE_SCRATCHPAD,
		want_th,
		sp[3],
		(uint8_t)((sp[4] & ~DS18B20_RESOLUTION_MASK) |
			  ((want_bits - 9) << 5)),
	};

	ret = w1_write_read(bus, &cfg, wr, sizeof(wr), NULL, 0);
	if (ret != 0) {
		printk("scratchpad write failed (%d)\n", ret);
		return;
	}

	ret = w1_write_read(bus, &cfg, &cmd, 1, sp, sizeof(sp));
	if (ret != 0) {
		printk("scratchpad re-read failed (%d)\n", ret);
		return;
	}

	printk("  wrote config 0x%02x (%d bit), read back 0x%02x (%d bit): %s\n",
	       wr[3], want_bits, sp[4], DS18B20_RESOLUTION_BITS(sp[4]),
	       ((wr[3] ^ sp[4]) & DS18B20_RESOLUTION_MASK) == 0
		       ? "accepted"
		       : "IGNORED -- part will not change resolution");
	printk("  wrote TH 0x%02x, read back 0x%02x: %s\n",
	       want_th, sp[2],
	       (want_th == sp[2]) ? "accepted -- WRITE SCRATCHPAD works"
				  : "IGNORED -- WRITE SCRATCHPAD does nothing");
}

void w1_search_callback(struct w1_rom rom, void *user_data)
{
	printk("Device found; family: 0x%02x, serial: 0x%016llx\n", rom.family,
		   w1_rom_to_uint64(&rom));
}

int main(void)
{
	const struct device *const dev = DEVICE_DT_GET(DT_NODELABEL(w1));

	if (!device_is_ready(dev))
	{
		printk("Device not ready\n");
		return 0;
	}

#if DT_NODE_HAS_STATUS(DT_NODELABEL(ds18b20_pwr), okay)
	/* The bus is dead until the switched rail is up, and this app leaves it
	 * on for its whole run rather than cycling it per reading. */
	const struct device *const pwr = DEVICE_DT_GET(DT_NODELABEL(ds18b20_pwr));

	if (regulator_enable(pwr) < 0) {
		printk("Failed to enable DS18B20 supply\n");
		return 0;
	}
#endif

	int num_devices = w1_search_rom(dev, w1_search_callback, NULL);

	printk("Number of devices found on bus: %d\n", num_devices);


	for (;;)
	{
		struct sensor_value temperature = {0};

		/* Repeated rather than run once at boot: this board's ST-Link
		 * clone cannot drive nRESET, so there is no way to re-attach
		 * RTT in time to catch a one-shot message at startup. */
		if (num_devices == 1) {
			ds18b20_probe_resolution(dev, 10);
		}

		sensors_read_temperature_ds18b20(&temperature);
		printk("[%08d] Temperature=%d.%d\n", k_uptime_get_32(), temperature.val1, temperature.val2);
		k_msleep(2000);
	}
	return 0;
}