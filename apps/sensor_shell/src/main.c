/*
 * Copyright (c) 2018 Diego Sueiro
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Interactive sensor and I2C shell, over RTT.
 *
 * There is no UART on this board (its pins are used for 1-Wire), so the shell
 * comes out over RTT -- attach with JLinkRTTClient or `west attach`. Drive it
 * with the `sensor` and `i2c` commands; see drivers/sensor/sensor_shell.c.
 *
 * main() runs an `i2c scan` at boot, which is the quickest way to find out
 * which sensor addresses are actually responding, then leaves the shell to it.
 *
 * The tightest app for RAM on this 16 KB part -- see CONFIG_ISR_STACK_SIZE in
 * prj.conf before adding anything here.
 */

#include <zephyr/shell/shell.h>
#include <zephyr/shell/shell_rtt.h>

int main(void)
{
	const struct shell *sh = shell_backend_rtt_get_ptr();

	shell_execute_cmd(sh, "i2c scan i2c@40003000");
	return 0;
}
