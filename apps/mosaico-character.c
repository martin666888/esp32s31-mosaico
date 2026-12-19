// SPDX-License-Identifier: GPL-2.0-only
#define _POSIX_C_SOURCE 200809L

#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>

#include "mosaico-panel-spi.h"
#include "mosaico-dock.h"

#define SCREEN_SIZE 480
#define STRIPE_ROWS 32
#define SPRITE_WIDTH 242
#define SPRITE_HEIGHT 400
#define SPRITE_X 119
#define SPRITE_Y 24
#define EYE_X 164
#define EYE_Y (SPRITE_Y + 106)
#define EYE_WIDTH 68
#define EYE_HEIGHT 48
#define BACKGROUND_HI 0xe7
#define BACKGROUND_LO 0xbc
#define TOUCH_ADDRESS 0x5a
#define TOUCH_ACK 0xab
#define LEGACY_PROJECT 0x542f

struct point {
    int x;
    int y;
};

enum eye_pose { EYE_OPEN, EYE_HALF_CLOSED, EYE_CLOSED, EYE_POSE_COUNT };

static const struct {
    enum eye_pose pose;
    int hold_ms;
} blink[] = {
    {EYE_HALF_CLOSED, 50},
    {EYE_CLOSED, 70},
    {EYE_HALF_CLOSED, 60},
    {EYE_OPEN, 0},
};
static volatile sig_atomic_t stopping;
static uint8_t sprite[SPRITE_HEIGHT][SPRITE_WIDTH * 2];
static uint8_t eye_pixels[EYE_POSE_COUNT][EYE_WIDTH * EYE_HEIGHT * 2];
static uint8_t stripe[STRIPE_ROWS * SCREEN_SIZE * 2];

static void stop(int signal_number)
{
    (void)signal_number;
    stopping = 1;
}

static void delay_ms(long milliseconds)
{
    struct timespec duration = {
        .tv_sec = milliseconds / 1000,
        .tv_nsec = (milliseconds % 1000) * 1000000L,
    };
    nanosleep(&duration, NULL);
}

static int64_t now_ms(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static int touch_transfer(int fd, struct i2c_msg *messages, unsigned int count)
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

static int touch_write(int fd, uint8_t *data, uint16_t size)
{
    struct i2c_msg message = {.addr = TOUCH_ADDRESS, .buf = data, .len = size};
    return touch_transfer(fd, &message, 1);
}

static int touch_read(int fd, uint16_t reg, uint8_t *data, uint16_t size)
{
    uint8_t address[] = {reg >> 8, reg & 0xff};
    struct i2c_msg messages[] = {
        {.addr = TOUCH_ADDRESS, .buf = address, .len = sizeof(address)},
        {.addr = TOUCH_ADDRESS, .flags = I2C_M_RD, .buf = data, .len = size},
    };
    return touch_transfer(fd, messages, 2);
}

static int touch_command(int fd, uint16_t command)
{
    uint8_t bytes[] = {command >> 8, command & 0xff};
    if (touch_write(fd, bytes, sizeof(bytes)) < 0)
        return -1;
    delay_ms(10);
    return 0;
}

/* Use the same CST9220 report mode as mosaico-touch-test. */
static int setup_touch(int fd, bool *legacy)
{
    uint8_t info[4];

    if (touch_command(fd, 0xd109) < 0 || touch_command(fd, 0xd11e) < 0)
        return -1;
    if (touch_read(fd, 0x0002, info, 2) == 0 && info[1] == 0x1e &&
        touch_command(fd, 0xd109) < 0)
        return -1;
    if (touch_command(fd, 0xd101) < 0 ||
        touch_read(fd, 0xd204, info, sizeof(info)) < 0)
        return -1;

    unsigned int project = info[0] | (info[1] << 8);
    unsigned int chip = info[2] | (info[3] << 8);
    if (chip != 0x9220 && chip != 0x9217) {
        errno = ENODEV;
        return -1;
    }
    *legacy = project == LEGACY_PROJECT;
    printf("Touch chip 0x%04x, project 0x%04x\n", chip, project);
    if (*legacy)
        return touch_command(fd, 0xd109);
    return 0;
}

/* A valid report without an active point means the finger was lifted. */
static int read_touch(int fd, bool legacy, struct point *point)
{
    uint8_t report[15];
    uint8_t ack[] = {0xd0, 0x00, TOUCH_ACK};

    if (touch_read(fd, 0xd000, report, sizeof(report)) < 0)
        return -1;
    if (!legacy && touch_write(fd, ack, sizeof(ack)) < 0)
        return -1;
    unsigned int count = report[5] & 0x7f;
    if (report[6] != TOUCH_ACK || report[0] == TOUCH_ACK || count > 2)
        return 0;

    *point = (struct point){-1, -1};
    for (unsigned int index = 0; index < count; ++index) {
        const uint8_t *finger = &report[index * 7];
        if ((finger[0] & 0x0e) != 6)
            continue;
        point->x = (finger[1] << 4) | (finger[3] >> 4);
        point->y = (finger[2] << 4) | (finger[3] & 0x0f);
        break;
    }
    return 1;
}

static int draw_character(int spi, uint32_t speed)
{
    if (set_window(spi, 0x2a, 0, SCREEN_SIZE - 1) < 0)
        return -1;

    for (int row = 0; row < SCREEN_SIZE; row += STRIPE_ROWS) {
        int rows = SCREEN_SIZE - row;
        if (rows > STRIPE_ROWS)
            rows = STRIPE_ROWS;
        for (int index = 0; index < rows; ++index) {
            uint8_t *line = stripe + index * SCREEN_SIZE * 2;
            for (int x = 0; x < SCREEN_SIZE; ++x) {
                line[x * 2] = BACKGROUND_HI;
                line[x * 2 + 1] = BACKGROUND_LO;
            }
            int sprite_row = row + index - SPRITE_Y;
            if (sprite_row >= 0 && sprite_row < SPRITE_HEIGHT)
                memcpy(line + SPRITE_X * 2, sprite[sprite_row], sizeof(sprite[sprite_row]));

            int screen_y = row + index;
            if (screen_y < DOCK_TOP || screen_y >= DOCK_BOTTOM)
                continue;
            for (int x = DOCK_LEFT; x < DOCK_RIGHT; ++x) {
                uint16_t color = dock_color(x, screen_y);
                line[x * 2] = color >> 8;
                line[x * 2 + 1] = color & 0xff;
            }
        }
        if (set_window(spi, 0x2b, row, row + rows - 1) < 0 ||
            panel_write(spi, 0x2c, stripe, rows * SCREEN_SIZE * 2, speed) < 0)
            return -1;
    }
    return 0;
}

/* One SPI pixel write per pose. Leave the rest of the screen in panel RAM. */
static int draw_eye(int spi, uint32_t speed, enum eye_pose pose)
{
    if (set_window(spi, 0x2a, EYE_X, EYE_X + EYE_WIDTH - 1) < 0 ||
        set_window(spi, 0x2b, EYE_Y, EYE_Y + EYE_HEIGHT - 1) < 0)
        return -1;
    return panel_write(spi, 0x2c, eye_pixels[pose], sizeof(eye_pixels[pose]), speed);
}

enum action { BACKGROUND, BLINK, CAMERA };

static enum action home_action(struct point point)
{
    if (dock_contains(point.x, point.y)) {
        if (point.x >= DOCK_SPLIT)
            return CAMERA;
        return BACKGROUND;
    }

    int row = point.y - SPRITE_Y;
    if (row < 0 || row >= SPRITE_HEIGHT)
        return BACKGROUND;
    /* Coordinates of the orange camera in the home image, with a small margin. */
    if (point.x >= 292 && point.x < 365 && row >= 151 && row < 206)
        return CAMERA;
    int column = point.x - SPRITE_X;
    if (column < 0 || column >= SPRITE_WIDTH)
        return BACKGROUND;

    const uint8_t *pixel = &sprite[row][column * 2];
    if (pixel[0] == BACKGROUND_HI && pixel[1] == BACKGROUND_LO)
        return BACKGROUND;
    return BLINK;
}

static pid_t start_camera(const char *program, int *control)
{
    int connection[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, connection) < 0)
        return -1;
    pid_t child = fork();
    if (child < 0) {
        int saved_error = errno;
        close(connection[0]);
        close(connection[1]);
        errno = saved_error;
        return child;
    }
    if (child > 0) {
        close(connection[1]);
        *control = connection[0];
        return child;
    }

    close(connection[0]);
    if (dup2(connection[1], STDIN_FILENO) < 0)
        _exit(126);
    close(connection[1]);
    int quiet = open("/dev/null", O_WRONLY);
    if (quiet < 0 || dup2(quiet, STDOUT_FILENO) < 0)
        _exit(126);
    close(quiet);
    execl(program, program, "--preview-mapped-te-control", (char *)NULL);
    _exit(127);
}

static bool hand_back_screen(int control)
{
    struct pollfd reply = {.fd = control, .events = POLLIN};
    char acknowledgment;
    if (send(control, "H", 1, MSG_NOSIGNAL) != 1 || poll(&reply, 1, 2000) <= 0)
        return false;
    return read(control, &acknowledgment, 1) == 1 && acknowledgment == 'H';
}

static void stop_camera(pid_t child)
{
    kill(child, SIGTERM);
    for (int tries = 0; tries < 100; ++tries) {
        if (waitpid(child, NULL, WNOHANG) == child)
            return;
        delay_ms(20);
    }
    kill(child, SIGKILL);
    while (waitpid(child, NULL, 0) < 0 && errno == EINTR)
        ;
}

static int show_home(int spi, uint32_t speed)
{
    const uint8_t native_order = 0;
    if (panel_write(spi, 0x36, &native_order, 1, 0) < 0)
        return -1;
    return draw_character(spi, speed);
}

static int run_home(int spi, int touch, bool legacy, uint32_t speed,
                    const char *camera_program)
{
    const size_t frame_count = sizeof(blink) / sizeof(blink[0]);
    size_t next_frame = frame_count;
    int64_t next_frame_ms = 0;
    int64_t blink_started_ms = 0;
    pid_t camera = 0;
    int control = -1;
    bool preview_visible = false;
    struct point pressed = {-1, -1};
    enum action action = BACKGROUND;
    int lock = -1;
    int result = -1;

    while (!stopping) {
        if (camera > 0 && waitpid(camera, NULL, WNOHANG) == camera) {
            fprintf(stderr, "Camera exited; returning home\n");
            close(control);
            control = -1;
            camera = 0;
            preview_visible = false;
        }
        if (!preview_visible && lock < 0) {
            lock = panel_lock();
            if (lock < 0 || show_home(spi, speed) < 0)
                goto done;
            next_frame = frame_count;
            pressed.x = -1;
            puts("Home ready");
        }

        struct point point;
        int report = read_touch(touch, legacy, &point);
        if (report < 0 && errno != EINTR)
            goto done;
        if (report > 0 && point.x >= 0 && pressed.x < 0) {
            pressed = point;
            action = home_action(point);
        }
        if (report > 0 && point.x < 0 && pressed.x >= 0) {
            printf("Tap at %d,%d\n", pressed.x, pressed.y);
            pressed.x = -1;
            if (preview_visible) {
                preview_visible = false;
                if (hand_back_screen(control)) {
                    printf("Preview hidden; capture retained (PID %ld)\n", (long)camera);
                } else {
                    fprintf(stderr, "Camera did not hand back the screen; stopping it\n");
                    close(control);
                    control = -1;
                    stop_camera(camera);
                    camera = 0;
                }
                continue;
            }
            if (action == CAMERA) {
                close(lock);
                lock = -1;
                if (camera == 0) {
                    camera = start_camera(camera_program, &control);
                    if (camera < 0)
                        goto done;
                    printf("Opening camera (PID %ld)\n", (long)camera);
                } else {
                    if (send(control, "G", 1, MSG_NOSIGNAL) != 1) {
                        close(control);
                        control = -1;
                        stop_camera(camera);
                        camera = 0;
                        continue;
                    }
                    printf("Preview resumed (PID %ld)\n", (long)camera);
                }
                preview_visible = true;
                continue;
            }
            if (action == BLINK && next_frame == frame_count) {
                next_frame = 0;
                blink_started_ms = now_ms();
                next_frame_ms = blink_started_ms;
            }
        }

        int64_t now = now_ms();
        if (!preview_visible && next_frame < frame_count && now >= next_frame_ms) {
            if (draw_eye(spi, speed, blink[next_frame].pose) < 0)
                goto done;
            next_frame_ms = now + blink[next_frame].hold_ms;
            ++next_frame;
            if (next_frame == frame_count)
                printf("Blink finished in %lld ms\n", (long long)(now_ms() - blink_started_ms));
        }
        if (!preview_visible && next_frame < frame_count)
            delay_ms(10);
        else
            delay_ms(20);
    }
    result = 0;

done:
    if (result < 0)
        perror("character screen");
    if (control >= 0)
        close(control);
    if (camera > 0)
        stop_camera(camera);
    if (lock >= 0)
        close(lock);
    return result;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "Usage: %s character.rgb565 camera-program\n", argv[0]);
        return EXIT_FAILURE;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    FILE *asset = fopen(argv[1], "rb");
    if (!asset) {
        perror(argv[1]);
        return EXIT_FAILURE;
    }
    if (fread(sprite, 1, sizeof(sprite), asset) != sizeof(sprite) ||
        fread(eye_pixels, 1, sizeof(eye_pixels), asset) != sizeof(eye_pixels) ||
        fgetc(asset) != EOF || ferror(asset)) {
        fprintf(stderr, "Expected %zu bytes of RGB565 animation data\n",
                sizeof(sprite) + sizeof(eye_pixels));
        fclose(asset);
        return EXIT_FAILURE;
    }
    fclose(asset);

    struct sigaction action = {.sa_handler = stop};
    if (sigaction(SIGINT, &action, NULL) < 0 || sigaction(SIGTERM, &action, NULL) < 0) {
        perror("install signal handler");
        return EXIT_FAILURE;
    }
    int spi = open("/dev/spidev3.0", O_RDWR | O_CLOEXEC);
    if (spi < 0) {
        perror("/dev/spidev3.0");
        return EXIT_FAILURE;
    }
    int touch = open("/dev/i2c-0", O_RDWR | O_CLOEXEC);
    if (touch < 0) {
        perror("/dev/i2c-0");
        close(spi);
        return EXIT_FAILURE;
    }

    bool legacy;
    uint32_t speed;
    int result = EXIT_FAILURE;
    if (setup_touch(touch, &legacy) < 0)
        perror("initialize CST9220");
    else if (ioctl(spi, SPI_IOC_RD_MAX_SPEED_HZ, &speed) < 0)
        perror("read panel SPI speed");
    else if (run_home(spi, touch, legacy, speed, argv[2]) == 0)
        result = EXIT_SUCCESS;
    close(touch);
    close(spi);
    return result;
}
