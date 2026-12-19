// SPDX-License-Identifier: GPL-2.0-only
#include <errno.h>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

/* Register and frame layout: Espressif esp_lcd_touch_cst9220 0.1.2. */
#define TOUCH_ADDRESS 0x5a
#define REPORT_ACK 0xab
#define LEGACY_PROJECT 0x542f
#define REPORT_BYTES 15

static void delay_ms(unsigned int milliseconds)
{
	struct timespec delay = {
		.tv_sec = milliseconds / 1000,
		.tv_nsec = (milliseconds % 1000) * 1000000L,
	};

	while (nanosleep(&delay, &delay) < 0 && errno == EINTR)
		;
}

static int touch_i2c(int fd, struct i2c_msg *messages, unsigned int count)
{
	struct i2c_rdwr_ioctl_data request = {.msgs = messages, .nmsgs = count};
	int result = ioctl(fd, I2C_RDWR, &request);

	if (result < 0)
		return -1;
	if ((unsigned int)result != count) {
		errno = EIO;
		return -1;
	}
	return 0;
}

static int touch_write(int fd, uint8_t *data, unsigned int size)
{
	struct i2c_msg message = {.addr = TOUCH_ADDRESS, .buf = data, .len = size};

	return touch_i2c(fd, &message, 1);
}

static int touch_read(int fd, uint16_t reg, uint8_t *data, unsigned int size)
{
	uint8_t address[] = {reg >> 8, reg & 0xff};
	struct i2c_msg messages[] = {
		{.addr = TOUCH_ADDRESS, .buf = address, .len = sizeof(address)},
		{.addr = TOUCH_ADDRESS, .flags = I2C_M_RD, .buf = data, .len = size},
	};

	return touch_i2c(fd, messages, 2);
}

static int touch_command(int fd, uint16_t command)
{
	uint8_t bytes[] = {command >> 8, command & 0xff};

	if (touch_write(fd, bytes, sizeof(bytes)) < 0)
		return -1;
	delay_ms(10);
	return 0;
}

static int check_es8311(int fd)
{
	uint8_t data[2];

	for (unsigned int index = 0; index < sizeof(data); ++index) {
		uint8_t reg = 0xfd + index;
		struct i2c_msg messages[] = {
			{.addr = 0x19, .buf = &reg, .len = 1},
			{.addr = 0x19, .flags = I2C_M_RD, .buf = &data[index], .len = 1},
		};

		if (touch_i2c(fd, messages, 2) < 0) {
			perror("read ES8311 chip ID");
			return EXIT_FAILURE;
		}
	}
	printf("ES8311 I2C chip ID: %02x %02x\n", data[0], data[1]);
	return data[0] == 0x83 && data[1] == 0x11 ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int argc, char **argv)
{
	uint8_t chip_info[4], report[REPORT_BYTES], ack[] = {0xd0, 0x00, REPORT_ACK};
	unsigned int project, chip;
	unsigned int marked = 0, changed = 0;
	uint8_t previous[7] = {0};
	int fd, prev_x = -1, prev_y = -1;
	bool saw_touch = false, saw_release = false;
	const char *phase = "select touch information page";
	int result = EXIT_FAILURE;
	bool codec = argc == 3 && !strcmp(argv[2], "--codec");
	bool watch = argc == 3 && !strcmp(argv[2], "--watch");

	if (argc != 2 && !codec && !watch) {
		fprintf(stderr, "Usage: %s /dev/i2c-0 [--codec|--watch] (after enabling panel rail)\n", argv[0]);
		return EXIT_FAILURE;
	}
	fd = open(argv[1], O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		perror(argv[1]);
		return EXIT_FAILURE;
	}

	if (codec) {
		result = check_es8311(fd);
		close(fd);
		return result;
	}

	if (touch_command(fd, 0xd109) < 0 ||
	    touch_command(fd, 0xd11e) < 0)
		goto fail;
	if (touch_read(fd, 0x0002, chip_info, 2) == 0 && chip_info[1] == 0x1e &&
	    touch_command(fd, 0xd109) < 0)
		goto fail;
	if (touch_command(fd, 0xd101) < 0)
		goto fail;
	phase = "read touch identification";
	if (touch_read(fd, 0xd204, chip_info, sizeof(chip_info)) < 0)
		goto fail;
	project = chip_info[0] | (chip_info[1] << 8);
	chip = chip_info[2] | (chip_info[3] << 8);
	printf("Touch chip=0x%04x project=0x%04x\n", chip, project);
	phase = "check touch identification";
	if (chip != 0x9220 && chip != 0x9217) {
		errno = ENODEV;
		goto fail;
	}
	phase = "switch legacy firmware to report mode";
	if (project == LEGACY_PROJECT && touch_command(fd, 0xd109) < 0)
		goto fail;
	puts(watch ? "Waiting for a touch and release" :
	     "Tap and lift on the display within 60 seconds");
	fflush(stdout);

	for (unsigned int sample = 0; watch || sample < 3000; ++sample) {
		int x = -1, y = -1;

		phase = "read touch report";
		if (touch_read(fd, 0xd000, report, sizeof(report)) < 0)
			goto fail;
		phase = "acknowledge touch report";
		if (project != LEGACY_PROJECT && touch_write(fd, ack, sizeof(ack)) < 0)
			goto fail;

		if (memcmp(previous, report, sizeof(previous))) {
			memcpy(previous, report, sizeof(previous));
			if (changed++ < 12)
				printf("frame: %02x %02x %02x %02x %02x %02x %02x\n",
				       report[0], report[1], report[2], report[3],
				       report[4], report[5], report[6]);
			fflush(stdout);
		}
		if (report[6] == REPORT_ACK)
			++marked;

		if (report[6] == REPORT_ACK && report[0] != REPORT_ACK &&
		    (report[5] & 0x7f) <= 2) {
			for (unsigned int index = 0; index < (report[5] & 0x7fU); ++index) {
				const uint8_t *point = &report[index ? 7 : 0];

				if ((point[0] & 0x0e) != 6)
					continue;
				x = (point[1] << 4) | (point[3] >> 4);
				y = (point[2] << 4) | (point[3] & 0x0f);
				break;
			}
			if (x >= 0 && y >= 0) {
				saw_touch = true;
				if (prev_x != x || prev_y != y)
					printf("touch x=%d y=%d\n", x, y);
			} else if (prev_x >= 0) {
				puts("touch released");
				saw_release = true;
			}
			prev_x = x;
			prev_y = y;
			fflush(stdout);
			if (saw_touch && saw_release) {
				result = EXIT_SUCCESS;
				break;
			}
		}
		delay_ms(20);
	}
	if (!saw_touch || !saw_release)
		fprintf(stderr, "Touch and release were not both observed (frames changed=%u, marked=%u)\n",
			changed, marked);
	close(fd);
	return result;

fail:
	perror(phase);
	close(fd);
	return EXIT_FAILURE;
}
