// SPDX-License-Identifier: GPL-2.0-only
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "mosaico-panel-spi.h"
#include "mosaico-dock.h"
#include "font8x16.h"
#include "boot-title.h"

enum { WIDTH = 480, ROWS = 32, LOG_ROWS = 9, LOG_COLS = 47 };
static char messages[LOG_ROWS][LOG_COLS + 1];
static int message_count;
static uint8_t stripe[ROWS][WIDTH * 2];
static uint8_t character[400][242 * 2];
static int panel = -1;
static uint32_t speed;

/* Keep only selected boot messages. Never display the command line or addresses. */
static void read_boot_messages(void)
{
    static const char *const prefixes[] = {
        "Linux version ", "Machine model: ", "riscv: base ISA ", "Memory: ",
        "clocksource: Switched to ", "dwc2 20300000.usb: EPs: ",
        "g_ncm gadget.0: g_ncm ready", "VFS: Mounted root ", "Run /sbin/init ",
    };
    char line[512];
    while (fgets(line, sizeof(line), stdin)) {
        char *text = strchr(line, ']');
        if (!text || message_count == LOG_ROWS)
            continue;
        text++;
        while (*text == ' ')
            text++;
        for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
            if (strncmp(text, prefixes[i], strlen(prefixes[i])) != 0)
                continue;
            if (strncmp(text, "dwc2 ", 5) == 0)
                text += strlen("dwc2 20300000.usb: ");
            if (strncmp(text, "clocksource:", 12) == 0)
                text += strlen("clocksource: Switched to ");
            size_t length = strcspn(text, "(\r\n");
            if (strncmp(text, "VFS:", 4) == 0) {
                length = strcspn(text, ")");
                if (text[length] == ')')
                    length++;
            }
            if (length > LOG_COLS)
                length = LOG_COLS;
            memcpy(messages[message_count++], text, length);
            break;
        }
    }
}

static uint16_t rgb(unsigned r, unsigned g, unsigned b)
{
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
}

static void put_pixel(uint8_t *line, int x, uint16_t color)
{
    line[2 * x] = color >> 8;
    line[2 * x + 1] = color & 255;
}

static void log_line(uint8_t *line, int y, int visible, int shift)
{
    int offset = y + shift - 38;
    if (offset < 0 || offset / 32 >= visible || offset % 32 >= 16)
        return;
    const char *text = messages[offset / 32];
    int brightness = 238 - shift * 9 / 10;
    uint16_t color = rgb(brightness - 10, brightness, brightness + 12);
    if (strncmp(text, "Linux version", 13) == 0)
        color = rgb(161, 200, 255);
    for (int column = 0; text[column]; column++) {
        unsigned ch = (unsigned char)text[column];
        uint8_t bits = font8x16[ch * 16 + offset % 32];
        for (int bit = 0; bit < 8; bit++) {
            if (bits & (0x80 >> bit))
                put_pixel(line, 26 + column * 9 + bit, color);
        }
    }
}

static void title_line(uint8_t *line, int y, int brightness, int cursor)
{
    int row = y - 148;
    if (row < 0 || row >= (int)sizeof(title) / (int)sizeof(title[0]))
        return;
    for (int x = 0; x < (int)sizeof(title[0]); x++) {
        int level = title[row][x] * brightness / 255;
        if (level == 0)
            continue;
        int red = 10 + level * 245 / 255;
        int blue = 17 + level * 238 / 255;
        if (row < 35 || row > 114)
            red = red * 93 / 100;
        put_pixel(line, x + 38, rgb(red, 12 + level * 243 / 255, blue));
    }
    if (row >= 163 && row < 183 && cursor) {
        for (int x = 63; x < 71; x++)
            put_pixel(line, x, rgb(cursor, cursor, cursor));
    }
}

/* Reveal the same RGB565 pixels the interactive home screen will take over. */
static void reveal_home(uint8_t *line, int y, int radius)
{
    int available = square(radius) - square(y - 240);
    if (available < 0)
        return;
    for (int x = 0; x < WIDTH; x++) {
        if (square(x - 240) > available)
            continue;
        if (x >= 119 && x < 361 && y >= 24 && y < 424)
            memcpy(line + 2 * x, character[y - 24] + 2 * (x - 119), 2);
        else if (dock_contains(x, y))
            put_pixel(line, x, dock_color(x, y));
        else
            put_pixel(line, x, 0xe7bc);
    }
}

static int draw_frame(int visible, int shift, int brightness, int cursor, int radius)
{
    if (panel >= 0 && set_window(panel, 0x2a, 0, WIDTH - 1) < 0)
        return -1;
    for (int top = 0; top < WIDTH; top += ROWS) {
        for (int row = 0; row < ROWS; row++) {
            int y = top + row;
            uint16_t dark = rgb(10, 12, 17);
            for (int x = 0; x < WIDTH; x++)
                put_pixel(stripe[row], x, dark);
            log_line(stripe[row], y, visible, shift);
            if (brightness)
                title_line(stripe[row], y, brightness, cursor);
            if (radius)
                reveal_home(stripe[row], y, radius);
        }
        if (panel < 0) {
            if (fwrite(stripe, 1, sizeof(stripe), stdout) != sizeof(stripe))
                return -1;
        } else if (set_window(panel, 0x2b, top, top + ROWS - 1) < 0 ||
                   panel_write(panel, 0x2c, stripe, sizeof(stripe), speed) < 0) {
            return -1;
        }
    }
    return 0;
}

static void pause_ms(int ms)
{
    if (panel < 0)
        return;
    struct timespec delay = {.tv_nsec = ms * 1000000L};
    nanosleep(&delay, NULL);
}

static int play(void)
{
    for (int i = 1; i <= message_count; i++) {
        if (draw_frame(i, 0, 0, 0, 0) < 0)
            return -1;
        pause_ms(55);
    }
    for (int i = 1; i <= 8; i++) {
        int shift = 215 * i * i * (24 - 2 * i) / 512;
        if (draw_frame(message_count, shift, i * 255 / 8, 0, 0) < 0)
            return -1;
        pause_ms(16);
    }
    for (int i = 0; i < 3; i++) {
        int cursor = i == 1 ? 60 : 245;
        if (draw_frame(message_count, 215, 255, cursor, 0) < 0)
            return -1;
        pause_ms(300);
    }
    for (int i = 1; i <= 12; i++) {
        int radius = 346 * i * i * (36 - 2 * i) / 1728;
        if (draw_frame(message_count, 215, 255, 245, radius) < 0)
            return -1;
        pause_ms(15);
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2 && !(argc == 3 && strcmp(argv[2], "--frames") == 0))
        return 2;
    FILE *file = fopen(argv[1], "rb");
    if (!file)
        return 1;
    size_t bytes = fread(character, 1, sizeof(character), file);
    fclose(file);
    if (bytes != sizeof(character))
        return 1;
    read_boot_messages();
    if (argc == 3)
        return play() < 0;

    int lock = panel_lock();
    if (lock < 0)
        return 1;
    panel = open("/dev/spidev3.0", O_RDWR | O_CLOEXEC);
    uint8_t native_order = 0;
    if (panel < 0 || ioctl(panel, SPI_IOC_RD_MAX_SPEED_HZ, &speed) < 0 ||
        panel_write(panel, 0x36, &native_order, 1, 0) < 0)
        return 1;
    int result = play();
    close(panel);
    close(lock);
    return result < 0;
}
