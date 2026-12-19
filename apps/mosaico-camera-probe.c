// SPDX-License-Identifier: GPL-2.0-only
#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <poll.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "mosaico-panel-spi.h"

#define RESET_GPIO 53
#define PWDN_GPIO 48
#define VSYNC_GPIO 55
#define IMAGE_WIDTH 640
#define IMAGE_HEIGHT 480
#define IMAGE_BYTES (IMAGE_WIDTH * IMAGE_HEIGHT * 2)
/* Private ioctl shared with the Mosaico DVP driver. */
#define MOSAICO_CAMERA_REFRESH _IO('M', 1)
#define MOSAICO_CAMERA_STREAM_ON _IO('M', 2)
#define OV3640_ADDR 0x3c
#define OV3640_PID_HIGH 0x300a
#define OV3640_PID_LOW 0x300b
#define OV3640_PID_A 0x364c
#define OV3640_PID_B 0x3641
#define SC101IOT_ADDR 0x68
#define SC101IOT_PAGE_SELECT 0xf0
#define SC101IOT_ID_PAGE 0x31
#define SC101IOT_PID_HIGH 0xf7
#define SC101IOT_PID_LOW 0xf8
#define SC101IOT_PID 0xda4a
#define SC101IOT_STREAM_REGISTER 0x00
#define SC101IOT_REG_DELAY 0xfe
#define SC101IOT_YUV422_FMT_UYVY 0x02

typedef struct {
	uint8_t reg;
	uint8_t val;
} sc101iot_reginfo_t;

#include "sc101iot-vga-uyvy.h"

static void delay_ms(unsigned int ms)
{
	struct timespec remaining = {.tv_sec = ms / 1000, .tv_nsec = (ms % 1000) * 1000000L};

	while (nanosleep(&remaining, &remaining) < 0 && errno == EINTR)
		;
}

static int request_controls(int chip)
{
	struct gpio_v2_line_request request = {
		.offsets = {RESET_GPIO, PWDN_GPIO},
		.num_lines = 2,
		.consumer = "mosaico-camera-probe",
		.config = {
			.flags = GPIO_V2_LINE_FLAG_OUTPUT,
			.num_attrs = 1,
			.attrs = {{
				.attr = {.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES, .values = 2},
				.mask = 3,
			}},
		},
	};

	if (ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &request) < 0)
		return -1;
	return request.fd;
}

static int control_set(int fd, unsigned int state)
{
	struct gpio_v2_line_values values = {.bits = state, .mask = 3};

	return ioctl(fd, GPIO_V2_LINE_SET_VALUES_IOCTL, &values);
}

static int transfer(int fd, struct i2c_msg *messages, unsigned int count)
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

static int sensor_read(int fd, uint16_t address, uint16_t reg,
		       unsigned int address_bytes, uint8_t *value)
{
	uint8_t reg_bytes[2] = {reg >> 8, reg & 0xff};
	struct i2c_msg messages[] = {
		{.addr = address, .len = address_bytes, .buf = reg_bytes + 2 - address_bytes},
		{.addr = address, .flags = I2C_M_RD, .len = 1, .buf = value},
	};

	return transfer(fd, messages, 2);
}

static int detect_sensor(int fd)
{
	uint8_t high, low;
	uint8_t sc_page[] = {SC101IOT_PAGE_SELECT, SC101IOT_ID_PAGE};
	struct i2c_msg page = {.addr = SC101IOT_ADDR, .len = sizeof(sc_page), .buf = sc_page};

	if (!sensor_read(fd, OV3640_ADDR, OV3640_PID_HIGH, 2, &high) &&
	    !sensor_read(fd, OV3640_ADDR, OV3640_PID_LOW, 2, &low)) {
		unsigned int pid = (high << 8) | low;

		printf("SCCB 0x%02x sensor ID: 0x%04x\n", OV3640_ADDR, pid);
		if (pid == OV3640_PID_A || pid == OV3640_PID_B) {
			puts("Detected OV3640");
			return pid;
		}
	}

	if (!transfer(fd, &page, 1) &&
	    !sensor_read(fd, SC101IOT_ADDR, SC101IOT_PID_HIGH, 1, &high) &&
	    !sensor_read(fd, SC101IOT_ADDR, SC101IOT_PID_LOW, 1, &low)) {
		unsigned int pid = (high << 8) | low;

		printf("SCCB 0x%02x sensor ID: 0x%04x\n", SC101IOT_ADDR, pid);
		if (pid == SC101IOT_PID) {
			puts("Detected SC101IOT");
			return pid;
		}
	}
	errno = ENODEV;
	return -1;
}

static int sc101iot_write(int fd, uint8_t reg, uint8_t value)
{
	uint8_t bytes[] = {reg, value};
	struct i2c_msg message = {.addr = SC101IOT_ADDR, .len = sizeof(bytes), .buf = bytes};

	return transfer(fd, &message, 1);
}

static int request_vsync(int chip)
{
	struct gpio_v2_line_request request = {
		.offsets = {VSYNC_GPIO},
		.num_lines = 1,
		.consumer = "mosaico-camera-vsync",
		.config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_RISING,
	};

	if (ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &request) < 0)
		return -1;
	return request.fd;
}

static int check_vsync(int fd)
{
	uint64_t previous = 0;

	for (unsigned int i = 0; i < 4; ++i) {
		struct pollfd pollfd = {.fd = fd, .events = POLLIN};
		struct gpio_v2_line_event edge;
		int ready;
		ssize_t bytes;

		do {
			ready = poll(&pollfd, 1, 500);
		} while (ready < 0 && errno == EINTR);
		if (ready < 0)
			return -1;
		if (!ready) {
			errno = ETIMEDOUT;
			return -1;
		}
		bytes = read(fd, &edge, sizeof(edge));
		if (bytes < 0)
			return -1;
		if (bytes != sizeof(edge) || edge.offset != VSYNC_GPIO ||
		    edge.id != GPIO_V2_LINE_EVENT_RISING_EDGE ||
		    edge.timestamp_ns <= previous) {
			errno = EIO;
			return -1;
		}
		if (previous)
			printf("VSYNC period: %llu us\n",
			       (unsigned long long)(edge.timestamp_ns - previous) / 1000);
		previous = edge.timestamp_ns;
	}
	return 0;
}

static int sc101iot_set_mode(int fd)
{
	const sc101iot_reginfo_t *mode = sc101iot_dvp_8bit_20Minput_640x480_yuv422_uyvy_15fps;
	unsigned int count = sizeof(sc101iot_dvp_8bit_20Minput_640x480_yuv422_uyvy_15fps) /
			     sizeof(*mode);

	for (unsigned int i = 0; i < count; ++i) {
		if (mode[i].reg == SC101IOT_REG_DELAY) {
			delay_ms(mode[i].val);
			continue;
		}
		if (sc101iot_write(fd, mode[i].reg, mode[i].val) < 0) {
			fprintf(stderr, "SC101IOT mode table failed at entry %u (register 0x%02x)\n",
				i, mode[i].reg);
			return -1;
		}
	}
	return sc101iot_write(fd, SC101IOT_PAGE_SELECT, SC101IOT_ID_PAGE);
}

static int sc101iot_stream_test(int fd, int chip)
{
	uint8_t state;
	int vsync, saved_error, result = -1;

	if (sc101iot_set_mode(fd) < 0)
		return -1;
	vsync = request_vsync(chip);
	if (vsync < 0)
		return -1;
	if (sc101iot_write(fd, SC101IOT_STREAM_REGISTER, 1) < 0)
		goto release;

	if (!sensor_read(fd, SC101IOT_ADDR, SC101IOT_STREAM_REGISTER, 1, &state)) {
		printf("SC101IOT 640x480 UYVY stream register: 0x%02x\n", state);
		if (state & 1)
			result = check_vsync(vsync);
		else
			errno = EIO;
	}
	saved_error = errno;
	if (sc101iot_write(fd, SC101IOT_STREAM_REGISTER, 0) < 0)
		result = -1;
	else
		errno = saved_error;
release:
	saved_error = errno;
	close(vsync);
	errno = saved_error;
	return result;
}

static uint8_t clamp_channel(int value)
{
	if (value < 0)
		return 0;
	if (value > 255)
		return 255;
	return value;
}

static void yuv_to_rgb(uint8_t *rgb, int y, int u, int v)
{
	int luminance = 298 * (y - 16);

	rgb[0] = clamp_channel((luminance + 409 * v + 128) >> 8);
	rgb[1] = clamp_channel((luminance - 100 * u - 208 * v + 128) >> 8);
	rgb[2] = clamp_channel((luminance + 516 * u + 128) >> 8);
}

static int read_row(int fd, uint8_t *row, size_t size)
{
	size_t remaining = size;

	while (remaining) {
		ssize_t got = read(fd, row + size - remaining, remaining);

		if (got < 0 && errno == EINTR)
			continue;
		if (got < 0)
			return -1;
		if (!got) {
			errno = EIO;
			return -1;
		}
		remaining -= got;
	}
	return 0;
}

static int save_ppm(int camera, const char *path)
{
	uint8_t uyvy[IMAGE_WIDTH * 2], rgb[IMAGE_WIDTH * 3];
	int output = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
	int saved_error;
	FILE *file;

	if (output < 0)
		return -1;
	file = fdopen(output, "wb");
	if (!file) {
		saved_error = errno;
		close(output);
		goto remove;
	}
	if (fprintf(file, "P6\n%d %d\n255\n", IMAGE_WIDTH, IMAGE_HEIGHT) < 0)
		goto fail;
	for (unsigned int row = 0; row < IMAGE_HEIGHT; row++) {
		if (read_row(camera, uyvy, sizeof(uyvy)) < 0)
			goto fail;
		for (unsigned int col = 0; col < IMAGE_WIDTH; col += 2) {
			const uint8_t *pair = &uyvy[2 * col];

			yuv_to_rgb(&rgb[3 * col], pair[1], pair[0] - 128, pair[2] - 128);
			yuv_to_rgb(&rgb[3 * (col + 1)], pair[3], pair[0] - 128, pair[2] - 128);
		}
		if (fwrite(rgb, 1, sizeof(rgb), file) != sizeof(rgb))
			goto fail;
	}
	if (fclose(file) == 0)
		return 0;
	saved_error = errno;
	goto remove;
fail:
	saved_error = errno;
	fclose(file);
remove:
	unlink(path);
	errno = saved_error;
	return -1;
}

#define PANEL_SIZE 480
#define PREVIEW_HEIGHT PANEL_SIZE
#define PREVIEW_WIDTH (PREVIEW_HEIGHT * IMAGE_HEIGHT / IMAGE_WIDTH)
#define CLEAR_ROWS 4
#define PREVIEW_SMALL_ROWS 22
#define PREVIEW_LARGE_ROWS 44
#define PREVIEW_LARGE_BUFSIZ 32768U
#define PANEL_TE_GPIO 43
#define PANEL_TEOFF 0x34
#define PANEL_TEON 0x35
#define PANEL_MADCTL 0x36
#define PANEL_TE_TIMEOUT_US 50000U
#define PANEL_TE_MAX_AGE_US 4000U
#define PREVIEW_BYTES (PREVIEW_WIDTH * PREVIEW_HEIGHT * 2)
/* Private SPI3.0 ioctl for a mapped, full RGB565 preview frame. */
#define MOSAICO_PANEL_PRESENT _IO(SPI_IOC_MAGIC, 0x40)
_Static_assert(PREVIEW_BYTES == 360 * 480 * 2, "mapped panel frame size");
#define PREVIEW_LEFT ((PANEL_SIZE - PREVIEW_WIDTH) / 2)
#define PREVIEW_TOP ((PANEL_SIZE - PREVIEW_HEIGHT) / 2)

static volatile sig_atomic_t preview_stop;

static void stop_preview(int signal_number)
{
	(void)signal_number;
	preview_stop = 1;
}

static int write_stripe(int panel, uint32_t pixel_hz, unsigned int row,
			unsigned int rows, const uint8_t *pixels, size_t length)
{
	if (set_window(panel, 0x2b, row, row + rows - 1) < 0)
		return -1;
	return panel_write(panel, 0x2c, pixels, length, pixel_hz);
}

static int clear_panel(int panel, uint32_t pixel_hz)
{
	uint8_t pixels[PANEL_SIZE * CLEAR_ROWS * 2] = {0};

	if (set_window(panel, 0x2a, 0, PANEL_SIZE - 1) < 0)
		return -1;
	for (unsigned int row = 0; row < PANEL_SIZE && !preview_stop; row += CLEAR_ROWS) {
		if (write_stripe(panel, pixel_hz, row, CLEAR_ROWS, pixels, sizeof(pixels)) < 0)
			return -1;
	}
	return 0;
}

static int read_preview_frame(int camera, uint8_t *image)
{
	size_t offset = 0;

	while (offset < IMAGE_BYTES) {
		ssize_t got = pread(camera, image + offset, IMAGE_BYTES - offset, offset);

		if (got < 0 && errno == EINTR)
			continue;
		if (got < 0)
			return -1;
		if (!got) {
			errno = EIO;
			return -1;
		}
		offset += got;
	}
	return 0;
}

struct preview_pixel {
	uint8_t high;
	uint8_t low;
};

static struct preview_pixel preview_rgb565(const uint8_t *pair)
{
	uint8_t rgb[3];
	uint16_t color;

	yuv_to_rgb(rgb, pair[1], pair[0] - 128, pair[2] - 128);
	color = ((uint16_t)(rgb[0] & 0xf8) << 8) |
		((uint16_t)(rgb[1] & 0xfc) << 3) | (rgb[2] >> 3);
	return (struct preview_pixel){color >> 8, color & 0xff};
}

#define PREVIEW_TILE 8
#define PREVIEW_TILE_OUT (PREVIEW_TILE * 3 / 2)
#define CAMERA_SAMPLE_WIDTH (IMAGE_WIDTH / 2)
#define CAMERA_SAMPLE_HEIGHT (IMAGE_HEIGHT / 2)

_Static_assert(CAMERA_SAMPLE_WIDTH % PREVIEW_TILE == 0 &&
	       CAMERA_SAMPLE_HEIGHT % PREVIEW_TILE == 0, "tile dimensions");

static void convert_preview_frame(const uint8_t *image, uint8_t *pixels)
{
	const size_t input_stride = IMAGE_WIDTH * 2;

	/* Convert adjacent camera samples together, then transpose and expand
	 * a small tile. This keeps both camera reads and pixel writes local.
	 */
	for (unsigned int sy = 0; sy < CAMERA_SAMPLE_HEIGHT; sy += PREVIEW_TILE) {
		unsigned int x = PREVIEW_WIDTH - (sy + PREVIEW_TILE) * 3 / 2;

		for (unsigned int sx = 0; sx < CAMERA_SAMPLE_WIDTH; sx += PREVIEW_TILE) {
			struct preview_pixel tile[PREVIEW_TILE][PREVIEW_TILE];
			unsigned int y = PREVIEW_HEIGHT - (sx + PREVIEW_TILE) * 3 / 2;

			for (unsigned int row = 0; row < PREVIEW_TILE; row++) {
				const uint8_t *in = image + (sy + row) * 2 * input_stride + sx * 4;

				for (unsigned int col = 0; col < PREVIEW_TILE; col++)
					tile[row][col] = preview_rgb565(in + col * 4);
			}
			for (unsigned int row = 0; row < PREVIEW_TILE; row += 2) {
				size_t offset = (size_t)(y + row * 3 / 2) * PREVIEW_WIDTH + x;
				struct preview_pixel *first = (struct preview_pixel *)pixels + offset;
				struct preview_pixel *second = first + PREVIEW_WIDTH;
				unsigned int high = PREVIEW_TILE - 1 - row;
				unsigned int low = high - 1;

				for (unsigned int col = 0; col < PREVIEW_TILE; col += 2) {
					unsigned int out = col * 3 / 2;
					unsigned int top = PREVIEW_TILE - 1 - col;
					unsigned int bottom = top - 1;

					first[out] = tile[top][high];
					first[out + 1] = tile[bottom][high];
					first[out + 2] = first[out + 1];
					second[out] = tile[top][low];
					second[out + 1] = tile[bottom][low];
					second[out + 2] = second[out + 1];
				}
				memcpy(second + PREVIEW_WIDTH, second,
				       PREVIEW_TILE_OUT * sizeof(*second));
			}
		}
	}
}

static int write_preview_pixels(int panel, uint32_t pixel_hz, const uint8_t *pixels,
				size_t length, int first, int more)
{
	const uint8_t header[] = {0x32, 0, 0x2c, 0};
	struct spi_ioc_transfer frame[] = {
		{.tx_buf = (uintptr_t)header, .len = sizeof(header),
		 .speed_hz = PANEL_COMMAND_HZ, .bits_per_word = 8, .tx_nbits = 1},
		{.tx_buf = (uintptr_t)pixels, .len = length,
		 .speed_hz = pixel_hz, .bits_per_word = 8, .tx_nbits = 4, .cs_change = more},
	};
	int sent;

	/* A final cs_change keeps CS asserted into the next message to this
	 * same device. The preview owns the panel lock for the whole frame.
	 */
	if (first)
		sent = ioctl(panel, SPI_IOC_MESSAGE(2), frame);
	else
		sent = ioctl(panel, SPI_IOC_MESSAGE(1), &frame[1]);
	if (sent < 0)
		return -1;
	if ((size_t)sent != length + (first ? sizeof(header) : 0)) {
		errno = EIO;
		return -1;
	}
	return 0;
}

static uint64_t monotonic_us(void)
{
	struct timespec now;

	clock_gettime(CLOCK_MONOTONIC, &now);
	return (uint64_t)now.tv_sec * 1000000 + now.tv_nsec / 1000;
}

struct panel_te {
	int fd;
	uint64_t last_edge_ns;
	uint32_t last_seqno;
	uint64_t period_us;
	uint64_t wait_us;
	unsigned int synced;
	unsigned int misses;
};

static int request_panel_te(int chip)
{
	struct gpio_v2_line_request request = {
		.offsets = {PANEL_TE_GPIO},
		.num_lines = 1,
		.consumer = "mosaico-co5300-te",
		.config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_RISING,
	};

	if (ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &request) < 0)
		return -1;
	return request.fd;
}

static int wait_panel_te(struct panel_te *te, uint64_t start)
{
	const uint64_t deadline = start + PANEL_TE_TIMEOUT_US;
	struct pollfd input = {.fd = te->fd, .events = POLLIN};

	while (!preview_stop) {
		struct gpio_v2_line_event edge;
		uint64_t now = monotonic_us();
		uint64_t event_us;
		uint32_t intervals;
		ssize_t bytes;
		int ready;

		if (now >= deadline)
			break;
		ready = poll(&input, 1, (int)((deadline - now + 999) / 1000));
		if (ready < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		if (!ready)
			continue;
		if (!(input.revents & POLLIN)) {
			errno = EIO;
			return -1;
		}

		bytes = read(te->fd, &edge, sizeof(edge));
		if (bytes < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		if (bytes != sizeof(edge) || edge.offset != PANEL_TE_GPIO ||
		    edge.id != GPIO_V2_LINE_EVENT_RISING_EDGE ||
		    edge.timestamp_ns <= te->last_edge_ns) {
			errno = EIO;
			return -1;
		}
		intervals = edge.line_seqno - te->last_seqno;
		if (te->last_edge_ns && intervals)
			te->period_us = (edge.timestamp_ns - te->last_edge_ns) / intervals / 1000;
		te->last_edge_ns = edge.timestamp_ns;
		te->last_seqno = edge.line_seqno;

		/* GPIO cdev queues pulses even while we convert or send a frame. */
		event_us = edge.timestamp_ns / 1000;
		now = monotonic_us();
		if (event_us >= start && now >= event_us &&
		    now - event_us <= PANEL_TE_MAX_AGE_US)
			return 0;
	}

	errno = preview_stop ? EINTR : ETIMEDOUT;
	return -1;
}

static void sync_panel_te(struct panel_te *te)
{
	uint64_t start = monotonic_us();

	if (wait_panel_te(te, start) == 0) {
		te->synced++;
	} else if (!preview_stop) {
		fprintf(stderr, "CO5300 TE: %s; continuing without synchronization\n",
			strerror(errno));
		te->misses++;
		close(te->fd);
		te->fd = -1;
	}
	te->wait_us += monotonic_us() - start;
}

static int display_frame(int panel, uint32_t pixel_hz, const uint8_t *pixels,
			 unsigned int rows_per_block, struct panel_te *te,
			 int mapped)
{
	const size_t stride = PREVIEW_WIDTH * 2;

	if (preview_stop)
		return 0;
	if (set_window(panel, 0x2a, PREVIEW_LEFT, PREVIEW_LEFT + PREVIEW_WIDTH - 1) < 0 ||
	    set_window(panel, 0x2b, PREVIEW_TOP, PREVIEW_TOP + PREVIEW_HEIGHT - 1) < 0)
		return -1;

	if (te && te->fd >= 0)
		sync_panel_te(te);
	if (preview_stop)
		return 0;
	if (mapped)
		return ioctl(panel, MOSAICO_PANEL_PRESENT, 0UL);

	/* Finish the active RAMWR before honoring a stop signal. */
	for (unsigned int row = 0; row < PREVIEW_HEIGHT; row += rows_per_block) {
		unsigned int rows = PREVIEW_HEIGHT - row;

		if (rows > rows_per_block)
			rows = rows_per_block;
		if (write_preview_pixels(panel, pixel_hz, pixels + row * stride,
					 rows * stride, row == 0, row + rows < PREVIEW_HEIGHT) < 0)
			return -1;
	}
	return 0;
}

struct preview_capture {
	sem_t request;
	sem_t complete;
	uint8_t *image;
	int error;
	unsigned int retries;
	uint64_t elapsed_us;
};

static void wait_capture_signal(sem_t *signal)
{
	while (sem_wait(signal) < 0 && errno == EINTR)
		;
}

static int acquire_preview_frame(int *camera, uint8_t *image, unsigned int *retries)
{
	for (unsigned int attempt = 0; ; attempt++) {
		int result;

		if (*camera < 0) {
			*camera = open("/dev/mosaico-camera", O_RDONLY | O_CLOEXEC);
			result = *camera;
			if (result >= 0) {
				if (ioctl(*camera, MOSAICO_CAMERA_STREAM_ON) == 0) {
					puts("DVP continuous capture enabled");
					fflush(stdout);
				} else if (errno != ENOTTY) {
					return -1;
				}
			}
		} else {
			result = ioctl(*camera, MOSAICO_CAMERA_REFRESH);
		}
		if (result >= 0)
			return read_preview_frame(*camera, image);
		if ((errno != ENODATA && errno != ETIMEDOUT) || attempt == 2)
			return -1;
		(*retries)++;
		delay_ms(40);
	}
}

static void *preview_capture_worker(void *arg)
{
	struct preview_capture *capture = arg;
	int camera = -1;

	for (;;) {
		uint64_t before;

		wait_capture_signal(&capture->request);
		if (!capture->image)
			break;

		capture->retries = 0;
		before = monotonic_us();
		capture->error = acquire_preview_frame(&camera, capture->image,
						       &capture->retries) < 0 ? errno : 0;
		capture->elapsed_us = monotonic_us() - before;
		sem_post(&capture->complete);
	}
	if (camera >= 0)
		close(camera);
	return NULL;
}

static int start_preview_worker(pthread_t *worker, struct preview_capture *capture)
{
	sigset_t set, old;
	int error;

	/* Keep the preview stop signals on the display thread. */
	sigemptyset(&set);
	sigaddset(&set, SIGINT);
	sigaddset(&set, SIGTERM);
	error = pthread_sigmask(SIG_BLOCK, &set, &old);
	if (error)
		return error;
	error = pthread_create(worker, NULL, preview_capture_worker, capture);
	pthread_sigmask(SIG_SETMASK, &old, NULL);
	return error;
}

#include "mosaico-camera-screen-control.h"

static int display_preview_stream(int panel, uint32_t pixel_hz,
				  struct preview_capture *capture, uint8_t *images,
				  struct panel_te *te, unsigned int rows_per_block,
				  uint8_t **mapped_frame,
				  struct camera_screen_control *control)
{
	uint8_t *pixels = mapped_frame ? NULL : images + 2 * IMAGE_BYTES;
	unsigned int slot = 0, frames = 0, retries = 0;
	uint64_t start = monotonic_us(), acquire_us = 0, convert_us = 0, draw_us = 0;

	capture->image = images;
	sem_post(&capture->request);
	for (;;) {
		uint8_t *current = images + slot * IMAGE_BYTES;
		uint64_t before, converted, drawn;

		wait_capture_signal(&capture->complete);
		if (preview_stop)
			return 0;
		if (capture->error) {
			errno = capture->error;
			return -1;
		}
		acquire_us += capture->elapsed_us;
		retries += capture->retries;

		/* Let the DVP driver allocate its contiguous buffers first. */
		if (!pixels) {
			void *frame = mmap(NULL, PREVIEW_BYTES, PROT_READ | PROT_WRITE,
					   MAP_SHARED, panel, 0);

			if (frame == MAP_FAILED)
				return -1;
			pixels = frame;
			*mapped_frame = frame;
		}

		if (control) {
			int resumed = camera_screen_update(control, panel, pixel_hz);
			if (resumed < 0) {
				if (preview_stop)
					return 0;
				return -1;
			}
			if (resumed > 0) {
				/* The pending image predates the hold. Fetch a fresh one. */
				sem_post(&capture->request);
				start = monotonic_us();
				frames = retries = 0;
				acquire_us = convert_us = draw_us = 0;
				continue;
			}
		}

		/* Capture into the other buffer while rendering this frame. */
		slot ^= 1;
		capture->image = images + slot * IMAGE_BYTES;
		sem_post(&capture->request);

		before = monotonic_us();
		convert_preview_frame(current, pixels);
		converted = monotonic_us();
		if (display_frame(panel, pixel_hz, pixels, rows_per_block, te, mapped_frame != NULL) < 0) {
			int error = errno;

			wait_capture_signal(&capture->complete);
			if (preview_stop && error == EINTR)
				return 0;
			errno = error;
			return -1;
		}
		drawn = monotonic_us();
		convert_us += converted - before;
		draw_us += drawn - converted;

		if (!preview_stop && ++frames == 10) {
			printf("Preview: %u frames in %llu ms (acquire=%llu ms, convert=%llu ms, "
			       "draw=%llu ms, retries=%u; stage times per frame; overlapping)\n",
			       frames, (unsigned long long)(drawn - start) / 1000,
			       (unsigned long long)acquire_us / (frames * 1000),
			       (unsigned long long)convert_us / (frames * 1000),
			       (unsigned long long)draw_us / (frames * 1000), retries);
			if (te) {
				printf("TE: %u/%u aligned, %u misses, pulse period %llu us, "
				       "wait %llu us/frame (included in draw)\n",
				       te->synced, frames, te->misses,
				       (unsigned long long)te->period_us,
				       (unsigned long long)(te->wait_us / frames));
				te->synced = te->misses = 0;
				te->wait_us = 0;
			}
			fflush(stdout);
			frames = retries = 0;
			acquire_us = convert_us = draw_us = 0;
			start = drawn;
		}
	}
}

static int preview_frames(int panel, uint32_t pixel_hz, struct panel_te *te,
			  unsigned int rows_per_block, int mapped,
			  struct camera_screen_control *control)
{
	uint8_t *images = malloc(2 * IMAGE_BYTES + (mapped ? 0 : PREVIEW_BYTES));
	uint8_t *mapped_frame = NULL;
	struct preview_capture capture;
	pthread_t worker;
	int result = -1, saved_error;

	if (!images)
		return -1;
	if (sem_init(&capture.request, 0, 0) < 0)
		goto free_images;
	if (sem_init(&capture.complete, 0, 0) < 0)
		goto destroy_request;
	errno = start_preview_worker(&worker, &capture);
	if (errno)
		goto destroy_complete;

	result = display_preview_stream(panel, pixel_hz, &capture, images, te,
					rows_per_block, mapped ? &mapped_frame : NULL, control);
	saved_error = errno;
	capture.image = NULL;
	sem_post(&capture.request);
	pthread_join(worker, NULL);
	if (mapped_frame)
		munmap(mapped_frame, PREVIEW_BYTES);
	errno = saved_error;
destroy_complete:
	saved_error = errno;
	sem_destroy(&capture.complete);
	errno = saved_error;
destroy_request:
	saved_error = errno;
	sem_destroy(&capture.request);
	errno = saved_error;
free_images:
	saved_error = errno;
	free(images);
	errno = saved_error;
	return result;
}

static unsigned int preview_rows_per_block(int force_small)
{
	unsigned int bufsiz = 0;
	FILE *file;

	if (force_small)
		return PREVIEW_SMALL_ROWS;
	file = fopen("/sys/module/spidev/parameters/bufsiz", "re");
	if (file) {
		if (fscanf(file, "%u", &bufsiz) != 1)
			bufsiz = 0;
		fclose(file);
	}
	return bufsiz >= PREVIEW_LARGE_BUFSIZ ? PREVIEW_LARGE_ROWS : PREVIEW_SMALL_ROWS;
}

static int preview_camera(int sensor, int chip, uint32_t requested_hz, int use_te,
			  int force_small_blocks, int mapped, int controlled)
{
	struct sigaction action = {.sa_handler = stop_preview};
	uint32_t mode, pixel_hz;
	const uint8_t orientation = 0, te_mode = 0;
	struct panel_te te = {.fd = -1};
	int panel = -1, saved_error, result = -1;
	int te_enabled = 0;
	unsigned int rows_per_block = preview_rows_per_block(force_small_blocks);
	int lock = panel_lock();
	struct camera_screen_control control = {
		.fd = STDIN_FILENO,
		.panel_lock_fd = lock,
		.owns_panel = 1,
	};

	if (lock < 0)
		return -1;
	if (sigaction(SIGINT, &action, NULL) < 0 || sigaction(SIGTERM, &action, NULL) < 0)
		goto done;
	panel = open("/dev/spidev3.0", O_RDWR | O_CLOEXEC);
	if (panel < 0 || ioctl(panel, SPI_IOC_RD_MODE32, &mode) < 0)
		goto done;
	if (ioctl(panel, SPI_IOC_RD_MAX_SPEED_HZ, &pixel_hz) < 0)
		goto done;
	if (!(mode & SPI_TX_QUAD) || (mode & (SPI_CPOL | SPI_CPHA)) ||
	    !pixel_hz || requested_hz > pixel_hz) {
		errno = EINVAL;
		goto done;
	}
	if (requested_hz)
		pixel_hz = requested_hz;

	/* Keep CO5300 in its native RAM write order while preview is running. */
	if (panel_write(panel, PANEL_MADCTL, &orientation, 1, 0) < 0)
		goto done;
	if (sc101iot_set_mode(sensor) < 0 ||
	    sc101iot_write(sensor, SC101IOT_STREAM_REGISTER, 1) < 0)
		goto done;

	if (clear_panel(panel, pixel_hz) == 0) {
		printf("Preview started: SC101IOT to CO5300, %ux%u window with software rotation, pixel SCK %u Hz, %u rows per block; no files written\n",
		       PREVIEW_WIDTH, PREVIEW_HEIGHT, (unsigned int)pixel_hz, rows_per_block);
		fflush(stdout);
		if (use_te && !preview_stop) {
			te.fd = request_panel_te(chip);
			if (te.fd < 0) {
				fprintf(stderr, "CO5300 TE GPIO%d unavailable: %s; "
					"continuing without synchronization\n",
					PANEL_TE_GPIO, strerror(errno));
			} else if (panel_write(panel, PANEL_TEON, &te_mode, 1, 0) < 0) {
				fprintf(stderr, "CO5300 TE enable failed: %s; "
					"continuing without synchronization\n", strerror(errno));
				close(te.fd);
				te.fd = -1;
			} else {
				te_enabled = 1;
				printf("CO5300 TE enabled on GPIO%d\n", PANEL_TE_GPIO);
				fflush(stdout);
			}
		}
		if (mapped)
			puts("Preview uses mapped RGB565 frame and one SPI message per image");

		result = preview_frames(panel, pixel_hz, use_te ? &te : NULL,
					rows_per_block, mapped, controlled ? &control : NULL);
	}
	saved_error = errno;
	if (sc101iot_write(sensor, SC101IOT_STREAM_REGISTER, 0) < 0)
		result = -1;
	else
		errno = saved_error;
done:
	saved_error = errno;
	if (te_enabled && control.owns_panel && panel_write(panel, PANEL_TEOFF, NULL, 0, 0) < 0)
		fprintf(stderr, "CO5300 TE disable failed: %s\n", strerror(errno));
	if (te.fd >= 0)
		close(te.fd);
	if (panel >= 0)
		close(panel);
	close(lock);
	errno = saved_error;
	return result;
}

static int capture_frame(int sensor, const char *path)
{
	int camera, saved_error, result;

	if (sc101iot_set_mode(sensor) < 0 ||
	    sc101iot_write(sensor, SC101IOT_STREAM_REGISTER, 1) < 0)
		return -1;

	/* Let the oscillator, exposure and DVP timing settle before one shot. */
	delay_ms(240);
	camera = open("/dev/mosaico-camera", O_RDONLY | O_CLOEXEC);
	saved_error = errno;
	if (sc101iot_write(sensor, SC101IOT_STREAM_REGISTER, 0) < 0) {
		if (camera >= 0)
			close(camera);
		return -1;
	}
	if (camera < 0) {
		errno = saved_error;
		return -1;
	}
	result = save_ppm(camera, path);
	saved_error = errno;
	close(camera);
	errno = saved_error;
	return result;
}

int main(int argc, char **argv)
{
	struct gpiochip_info chip_info;
	int i2c = -1, chip = -1, controls = -1;
	int pid;
	int arg = 1;
	const char *bus_path = "/dev/i2c-1";
	const char *gpio_path = "/dev/gpiochip0";
	const char *capture_path = NULL;
	const char *phase = "open H2 I2C1";
	int result = EXIT_FAILURE;
	int stream_test, preview = 0, use_te = 0, small_blocks = 0, mapped = 0;
	int controlled = 0;
	uint32_t requested_hz = 0;

	if (argc >= 3 && argv[1][0] != '-') {
		bus_path = argv[1];
		gpio_path = argv[2];
		arg += 2;
	}
	stream_test = argc == arg + 1 && !strcmp(argv[arg], "--stream-test");
	if (argc == arg + 1) {
		if (!strcmp(argv[arg], "--preview-1mhz"))
			requested_hz = PANEL_COMMAND_HZ;
		else if (!strcmp(argv[arg], "--preview-20mhz"))
			requested_hz = 20000000U;
		mapped = !strcmp(argv[arg], "--preview-mapped") ||
			 !strcmp(argv[arg], "--preview-mapped-te");
		use_te = !strcmp(argv[arg], "--preview-te") ||
			 !strcmp(argv[arg], "--preview-mapped-te");
		controlled = !strcmp(argv[arg], "--preview-mapped-te-control");
		if (controlled) {
			mapped = 1;
			use_te = 1;
		}
		small_blocks = !strcmp(argv[arg], "--preview-small-blocks");
		preview = requested_hz || use_te || small_blocks || mapped ||
			  !strcmp(argv[arg], "--preview");
	}
	if (argc == arg + 2 && !strcmp(argv[arg], "--capture"))
		capture_path = argv[arg + 1];
	if (argc != arg && !stream_test && !capture_path && !preview) {
		fprintf(stderr, "Usage: %s [/dev/i2c-1 /dev/gpiochipN] "
			"[--stream-test | --capture FILE.ppm | --preview | --preview-te | --preview-small-blocks | --preview-mapped | --preview-mapped-te | --preview-mapped-te-control | --preview-20mhz | --preview-1mhz]\n", argv[0]);
		return EXIT_FAILURE;
	}
	i2c = open(bus_path, O_RDWR | O_CLOEXEC);
	if (i2c < 0)
		goto done;
	phase = "verify board GPIO chip";
	chip = open(gpio_path, O_RDWR | O_CLOEXEC);
	if (chip < 0 || ioctl(chip, GPIO_GET_CHIPINFO_IOCTL, &chip_info) < 0)
		goto done;
	if (strcmp(chip_info.label, "20583000.gpio") || chip_info.lines <= RESET_GPIO) {
		errno = ENODEV;
		goto done;
	}

	phase = "claim camera reset and power-down";
	controls = request_controls(chip);
	if (controls < 0)
		goto done;
	delay_ms(10);
	phase = "wake camera with reset asserted";
	if (control_set(controls, 0) < 0)
		goto done;
	delay_ms(20);
	phase = "release camera reset";
	if (control_set(controls, 1) < 0)
		goto done;
	delay_ms(50);
	phase = "identify the camera over SCCB";
	pid = detect_sensor(i2c);
	if (pid < 0)
		goto done;
	if ((stream_test || capture_path || preview) && pid != SC101IOT_PID) {
		phase = "expected an SC101IOT for VGA capture";
		errno = EOPNOTSUPP;
		goto done;
	}
	if (stream_test) {
		phase = "test SC101IOT stream configuration";
		if (sc101iot_stream_test(i2c, chip) < 0)
			goto done;
	}
	if (capture_path) {
		phase = "capture 640x480 and save PPM";
		if (capture_frame(i2c, capture_path) < 0)
			goto done;
		printf("Saved 640x480 photo to %s\n", capture_path);
	}
	if (preview) {
		phase = "live camera preview";
		if (preview_camera(i2c, chip, requested_hz, use_te, small_blocks, mapped, controlled) < 0)
			goto done;
	}
	result = EXIT_SUCCESS;

done:
	if (result != EXIT_SUCCESS)
		perror(phase);
	if (controls >= 0) {
		if (control_set(controls, 2) < 0) {
			perror("return camera to reset and power-down");
			result = EXIT_FAILURE;
		}
		close(controls);
	}
	if (chip >= 0)
		close(chip);
	if (i2c >= 0)
		close(i2c);
	return result;
}
