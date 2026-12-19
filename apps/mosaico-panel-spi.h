// SPDX-License-Identifier: GPL-2.0-only
#ifndef MOSAICO_PANEL_SPI_H
#define MOSAICO_PANEL_SPI_H

#include <errno.h>
#include <fcntl.h>
#include <linux/spi/spidev.h>
#include <stdint.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define PANEL_COMMAND_HZ 1000000U

static int panel_lock(void)
{
	int fd = open("/run/mosaico-panel.lock", O_CREAT | O_RDWR | O_CLOEXEC, 0600);

	if (fd < 0)
		return -1;
	if (flock(fd, LOCK_EX) == 0)
		return fd;
	int saved_error = errno;

	close(fd);
	errno = saved_error;
	return -1;
}

static int panel_write(int spi, uint8_t command, const void *data,
		       unsigned int len, uint32_t pixel_hz)
{
	const uint8_t header[] = {pixel_hz ? 0x32 : 0x02, 0, command, 0};
	struct spi_ioc_transfer transfers[2] = {
		{
			.tx_buf = (uintptr_t)header,
			.len = sizeof(header),
			.speed_hz = PANEL_COMMAND_HZ,
			.bits_per_word = 8,
			.tx_nbits = 1,
		}, {
			.tx_buf = (uintptr_t)data,
			.len = len,
			.speed_hz = pixel_hz ? pixel_hz : PANEL_COMMAND_HZ,
			.bits_per_word = 8,
			.tx_nbits = pixel_hz ? 4 : 1,
		},
	};
	int result;

	if (len)
		result = ioctl(spi, SPI_IOC_MESSAGE(2), transfers);
	else
		result = ioctl(spi, SPI_IOC_MESSAGE(1), transfers);
	if (result < 0)
		return -1;
	if ((unsigned int)result != sizeof(header) + len) {
		errno = EIO;
		return -1;
	}
	return 0;
}

static int set_window(int spi, uint8_t command, unsigned int start,
		      unsigned int end)
{
	const uint8_t coordinates[] = {start >> 8, start & 0xff, end >> 8, end & 0xff};

	return panel_write(spi, command, coordinates, sizeof(coordinates), 0);
}

#endif
