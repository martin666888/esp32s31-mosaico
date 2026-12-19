// SPDX-License-Identifier: GPL-2.0-only
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define PCM_RATE 16000
#define CLIP_BYTES (64 * 1024)
#define PI 3.14159265358979323846

static int16_t samples[CLIP_BYTES / sizeof(int16_t)];

static size_t make_tone(void)
{
	for (unsigned int i = 0; i < PCM_RATE; ++i) {
		unsigned int start = i < PCM_RATE / 2 ? PCM_RATE / 20 : PCM_RATE * 11 / 20;
		unsigned int length = PCM_RATE * 7 / 20;
		unsigned int hz = i < PCM_RATE / 2 ? 440 : 660;
		double envelope;
		int16_t sample;

		if (i < start || i >= start + length)
			continue;
		envelope = fmin(1.0, fmin(i - start, start + length - i) / 160.0);
		sample = (int16_t)(2800 * envelope * sin(2.0 * PI * hz * (i - start) / PCM_RATE));
		samples[2 * i] = sample;
		samples[2 * i + 1] = sample;
	}
	return PCM_RATE * 2 * sizeof(int16_t);
}

static size_t load_clip(const char *path)
{
	FILE *input = fopen(path, "rb");
	size_t size;

	if (!input) {
		perror(path);
		return 0;
	}
	size = fread(samples, 1, sizeof(samples), input);
	if (ferror(input) || fgetc(input) != EOF || ferror(input) ||
	    !size || size % (2 * sizeof(int16_t))) {
		fprintf(stderr, "Expected 1 to 16384 stereo S16_LE frames (16 kHz)\n");
		size = 0;
	}
	fclose(input);
	return size;
}

int main(int argc, char **argv)
{
	size_t size;
	ssize_t written;
	int device;

	if (argc != 2) {
		fprintf(stderr, "Usage: %s --tone | stereo-s16le-16k.pcm\n", argv[0]);
		return EXIT_FAILURE;
	}
	size = !strcmp(argv[1], "--tone") ? make_tone() : load_clip(argv[1]);
	if (!size)
		return EXIT_FAILURE;
	device = open("/dev/mosaico-pcm", O_WRONLY | O_CLOEXEC);
	if (device < 0) {
		perror("/dev/mosaico-pcm");
		return EXIT_FAILURE;
	}
	do {
		written = write(device, samples, size);
	} while (written < 0 && errno == EINTR);
	if (written < 0)
		perror("speaker PCM");
	close(device);
	if (written != (ssize_t)size)
		return EXIT_FAILURE;
	printf("Speaker PCM completed: %zu bytes\n", size);
	return EXIT_SUCCESS;
}
