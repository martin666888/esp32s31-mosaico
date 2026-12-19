// SPDX-License-Identifier: GPL-2.0-only
#ifndef MOSAICO_CAMERA_SCREEN_CONTROL_H
#define MOSAICO_CAMERA_SCREEN_CONTROL_H

#include <sys/socket.h>

struct camera_screen_control {
    int fd;
    int panel_lock_fd;
    int owns_panel;
};

/* Called between frames. Keep the capture fd and its DMA buffers allocated. */
static int camera_screen_update(struct camera_screen_control *control,
                                int panel, uint32_t pixel_hz)
{
    struct pollfd command = {.fd = control->fd, .events = POLLIN};
    int ready = poll(&command, 1, 0);
    if (ready <= 0)
        return ready;

    char request;
    if (read(control->fd, &request, 1) != 1 || request != 'H') {
        errno = EPROTO;
        return -1;
    }
    if (flock(control->panel_lock_fd, LOCK_UN) < 0)
        return -1;
    control->owns_panel = 0;
    if (send(control->fd, "H", 1, MSG_NOSIGNAL) != 1)
        return -1;

    if (preview_stop) {
        errno = EINTR;
        return -1;
    }
    if (read(control->fd, &request, 1) != 1 || request != 'G') {
        errno = EPROTO;
        return -1;
    }
    if (flock(control->panel_lock_fd, LOCK_EX) < 0)
        return -1;
    control->owns_panel = 1;
    if (clear_panel(panel, pixel_hz) < 0)
        return -1;
    return 1;
}

#endif
