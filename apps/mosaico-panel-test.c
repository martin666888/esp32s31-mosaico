// SPDX-License-Identifier: GPL-2.0-only
#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <linux/spi/spidev.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "mosaico-panel-spi.h"

#define PANEL_WIDTH 480
#define PANEL_HEIGHT 480
#define STRIPE_LINES 4
#define RAIL_GPIO 60
#define RESET_GPIO 44

static bool blank_pattern;

static void delay_ms(unsigned int milliseconds)
{
	struct timespec delay = {
		.tv_sec = milliseconds / 1000,
		.tv_nsec = (milliseconds % 1000) * 1000000L,
	};

	while (nanosleep(&delay, &delay) < 0 && errno == EINTR)
		;
}

static int request_output(int chip, unsigned int offset, int value)
{
	struct gpio_v2_line_request request = {
		.offsets = {offset},
		.num_lines = 1,
		.consumer = "mosaico-co5300-test",
		.config = {
			.flags = GPIO_V2_LINE_FLAG_OUTPUT,
			.num_attrs = 1,
			.attrs = {{
				.attr = {
					.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES,
					.values = value,
				},
				.mask = 1,
			}},
		},
	};

	if (ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &request) < 0)
		return -1;
	return request.fd;
}

static int panel_init(int spi)
{
	/* ESP-Mosaico BSP, onboard/display.c: board-specific CO5300 setup. */
	static const struct {
		uint8_t command;
		uint8_t value;
		uint8_t len;
		unsigned int delay_ms;
	} init[] = {
		{ 0x36, 0x00, 1, 0 },
		{ 0x3a, 0x55, 1, 0 },
		{ 0x11, 0x00, 0, 600 },
		{ 0xfe, 0x20, 1, 0 },
		{ 0x19, 0x10, 1, 0 },
		{ 0x1c, 0xa0, 1, 0 },
		{ 0xfe, 0x00, 1, 0 },
		{ 0xc4, 0x80, 1, 0 },
		{ 0x3a, 0x55, 1, 0 },
		{ 0x53, 0x20, 1, 0 },
		{ 0x51, 0xff, 1, 0 },
		{ 0x63, 0xff, 1, 0 },
		{ 0x29, 0x00, 0, 600 },
	};

	for (unsigned int index = 0; index < sizeof(init) / sizeof(init[0]); ++index) {
		if (panel_write(spi, init[index].command, &init[index].value,
				init[index].len, 0) < 0) {
			fprintf(stderr, "CO5300 initialization command 0x%02x failed\n",
				init[index].command);
			return -1;
		}
		if (init[index].delay_ms)
			delay_ms(init[index].delay_ms);
	}
	return 0;
}

static int draw_pattern_locked(int spi, uint32_t pixel_hz, bool touched)
{
	static const uint16_t colors[] = {0xf800, 0x07e0, 0x001f, 0xffff, 0x0000};
	uint8_t pixels[PANEL_WIDTH * STRIPE_LINES * 2];

	for (unsigned int row = 0; row < STRIPE_LINES; ++row) {
		for (unsigned int col = 0; col < PANEL_WIDTH; ++col) {
			unsigned int band = col * (sizeof(colors) / sizeof(colors[0])) /
					    PANEL_WIDTH;
			uint16_t color = blank_pattern ? 0x0000 : touched ? 0x07e0 : colors[band];
			unsigned int offset = (row * PANEL_WIDTH + col) * 2;

			pixels[offset] = color >> 8;
			pixels[offset + 1] = color & 0xff;
		}
	}

	if (set_window(spi, 0x2a, 0, PANEL_WIDTH - 1) < 0)
		return -1;
	for (unsigned int row = 0; row < PANEL_HEIGHT; row += STRIPE_LINES) {
		if (set_window(spi, 0x2b, row, row + STRIPE_LINES - 1) < 0 ||
		    panel_write(spi, 0x2c, pixels, sizeof(pixels), pixel_hz) < 0) {
			fprintf(stderr, "CO5300 pixel transfer failed at row %u\n", row);
			return -1;
		}
	}
	return 0;
}

static int draw_pattern(int spi, uint32_t pixel_hz, bool touched)
{
	int lock = panel_lock();
	int result, saved_error;

	if (lock < 0)
		return -1;
	result = draw_pattern_locked(spi, pixel_hz, touched);
	saved_error = errno;
	close(lock);
	errno = saved_error;
	return result;
}

int main(int argc, char **argv)
{
	struct gpiochip_info chip_info;
	const struct gpio_v2_line_values reset_release = {.bits = 1, .mask = 1};
	uint32_t mode, pixel_hz;
	int spi = -1, chip = -1, rail = -1, reset = -1;
	const char *phase = "open SPI";
	int result = EXIT_FAILURE;
	bool watch = argc == 6 && !strcmp(argv[5], "--watch");
	bool hold = argc == 4 && !strcmp(argv[3], "--hold");

	if (argc != 3 && argc != 5 && !watch && !hold) {
		fprintf(stderr, "Usage: %s /dev/spidev3.0 /dev/gpiochipN [--hold | touch-test /dev/i2c-0 [--watch]]\n", argv[0]);
		return EXIT_FAILURE;
	}

	spi = open(argv[1], O_RDWR | O_CLOEXEC);
	if (spi < 0)
		goto done;
	phase = "read SPI mode provisioned by the device tree";
	if (ioctl(spi, SPI_IOC_RD_MODE32, &mode) < 0 ||
	    ioctl(spi, SPI_IOC_RD_MAX_SPEED_HZ, &pixel_hz) < 0)
		goto done;
	if (!(mode & SPI_TX_QUAD) || (mode & (SPI_CPOL | SPI_CPHA)) || !pixel_hz) {
		errno = EINVAL;
		goto done;
	}

	phase = "open GPIO chip";
	chip = open(argv[2], O_RDWR | O_CLOEXEC);
	if (chip < 0 || ioctl(chip, GPIO_GET_CHIPINFO_IOCTL, &chip_info) < 0)
		goto done;
	if (strcmp(chip_info.label, "20583000.gpio") ||
	    chip_info.lines <= RAIL_GPIO) {
		errno = ENODEV;
		goto done;
	}
	phase = "assert panel reset";
	reset = request_output(chip, RESET_GPIO, 0);
	if (reset < 0)
		goto done;
	phase = "enable panel rail";
	rail = request_output(chip, RAIL_GPIO, 0);
	if (rail < 0)
		goto done;
	delay_ms(50);
	phase = "release panel reset";
	if (ioctl(reset, GPIO_V2_LINE_SET_VALUES_IOCTL, &reset_release) < 0)
		goto done;
	delay_ms(150);
	phase = "initialize CO5300";
	if (panel_init(spi) < 0)
		goto done;
	phase = "draw color bars";
	blank_pattern = hold;
	if (draw_pattern(spi, pixel_hz, false) < 0)
		goto done;
	if (hold) {
		/* Keep the rail and reset lines claimed for the camera preview. */
		puts("CO5300 commands and 480x480 RGB565 black frame sent");
		fflush(stdout);
		for (;;)
			pause();
	}
	printf("CO5300 pixel SCK requested: %u Hz\n", (unsigned int)pixel_hz);
	puts("CO5300 commands and 480x480 RGB565 color bars sent");
	fflush(stdout);
	if (argc >= 5) {
		pid_t child;
		pid_t waited;
		int status;

		/* Keep the GPIO line handles open while checking the touch panel. */
		phase = "start touch test";
		child = fork();
		if (child < 0)
			goto done;
		if (!child) {
			if (watch)
				execl(argv[3], argv[3], argv[4], "--watch", (char *)NULL);
			else
				execl(argv[3], argv[3], argv[4], (char *)NULL);
			perror(argv[3]);
			_exit(EXIT_FAILURE);
		}
		do {
			waited = waitpid(child, &status, 0);
		} while (waited < 0 && errno == EINTR);
		phase = "wait for touch test";
		if (waited < 0)
			goto done;
		if (!WIFEXITED(status) || WEXITSTATUS(status) != EXIT_SUCCESS) {
			phase = "touch test did not pass";
			errno = EIO;
			goto done;
		}
		phase = "update display after touch";
		if (draw_pattern(spi, pixel_hz, true) < 0)
			goto done;
		puts("Touch accepted; green frame sent");
		fflush(stdout);
		while (watch)
			pause();
	}
	result = EXIT_SUCCESS;

done:
	if (result != EXIT_SUCCESS)
		perror(phase);
	if (reset >= 0)
		close(reset);
	if (rail >= 0)
		close(rail);
	if (chip >= 0)
		close(chip);
	if (spi >= 0)
		close(spi);
	return result;
}
