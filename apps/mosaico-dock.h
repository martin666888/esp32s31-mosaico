// SPDX-License-Identifier: GPL-2.0-only
#ifndef MOSAICO_DOCK_H
#define MOSAICO_DOCK_H

#include <stdbool.h>
#include <stdint.h>

enum {
    DOCK_LEFT = 166,
    DOCK_SPLIT = 240,
    DOCK_RIGHT = 314,
    DOCK_TOP = 432,
    DOCK_BOTTOM = 476,
};

static bool dock_contains(int x, int y)
{
    return x >= DOCK_LEFT && x < DOCK_RIGHT && y >= DOCK_TOP && y < DOCK_BOTTOM;
}

static int square(int value)
{
    return value * value;
}

/* Coordinates inside the capsule are measured relative to its center line. */
static uint16_t dock_color(int x, int y)
{
    const uint16_t background = 0xe7bc;
    const uint16_t teal = 0x124a;
    const uint16_t mint = 0xbf36;
    const uint16_t cream = 0xffbc;
    const int radius = 22;
    int from_middle = y - (DOCK_TOP + radius);
    int from_end = 0;
    if (x < DOCK_LEFT + radius)
        from_end = DOCK_LEFT + radius - x;
    else if (x > DOCK_RIGHT - radius - 1)
        from_end = x - (DOCK_RIGHT - radius - 1);
    if (square(from_end) + square(from_middle) >= square(radius))
        return background;

    if (x < DOCK_SPLIT) {
        int dx = x - 203;
        int distance = dx < 0 ? -dx : dx;
        bool roof = distance <= 12 && from_middle >= distance - 12 &&
                    from_middle < distance - 8;
        bool wall = distance <= 8 && from_middle >= -3 && from_middle <= 10;
        bool door = distance <= 3 && from_middle >= 3;
        if (roof || (wall && !door))
            return teal;
        if (square(dx) + square(from_middle) < square(18))
            return mint;
        return teal;
    }

    int dx = x - 277;
    int lens = square(dx) + square(from_middle);
    if (lens <= square(6) && lens >= square(4))
        return teal;
    if (dx >= -12 && dx <= 12 && from_middle >= -8 && from_middle <= 8)
        return cream;
    if (dx >= -7 && dx <= 2 && from_middle >= -11 && from_middle < -8)
        return cream;
    return teal;
}

#endif
