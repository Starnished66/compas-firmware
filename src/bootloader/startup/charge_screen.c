#include "charge_screen.h"
#include "charge_draw.h"
#include "../display/fb_draw.h"
#include "../../hardware/power/charge_boot.h"
#include "../../hardware/power/battery.h"
#include "../../hardware/power/charge_limiter.h"
#include "../../hardware/input/input_device_utils.h"
#include "../../hardware/indicators/backlight.h"
#include "../../core/persistence/storage_paths.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/reboot.h>
#include <time.h>
#include <unistd.h>

static long long milliseconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* The player's charge limit in percent, 0 when off. */
static int saved_limit(void) {
    FILE *f = fopen(SETTINGS_FILE_PATH, "r");
    if (!f) return 0;
    char line[256];
    bool enabled = false;
    int percent = CHARGE_LIMIT_VOLTAGE_PERCENT;
    while (fgets(line, sizeof(line), f)) {
        int value;
        if (sscanf(line, "charge_limiter_enabled=%d", &value) == 1) enabled = value != 0;
        else if (sscanf(line, "charge_limit_percent=%d", &value) == 1 && (value == 80 || value == 90)) percent = value;
    }
    fclose(f);
    return enabled ? percent : 0;
}

static int open_keys(void) {
    char path[64];
    static const char * const names[] = { "md-gpio-keys", "jz adc keyboard" };
    for (unsigned i = 0; i < sizeof(names)/sizeof(names[0]); i++) {
        if (!find_input_device_by_name(names[i], path, sizeof(path))) continue;
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0) return fd;
    }
    return -1;
}

static int key_state(int fd) {
    unsigned char keys[KEY_MAX / 8 + 1] = {0};
    if (ioctl(fd, EVIOCGKEY(sizeof(keys)), keys) < 0) return -1;
    return !!(keys[KEY_POWER / 8] & (1u << (KEY_POWER % 8)));
}

void charge_screen_reveal(void) {
    backlight_set_screen_on(true);
    /* Let the brightness worker finish before this process exits. */
    long long until = milliseconds() + 1000;
    while (!backlight_screen_is_visible() && milliseconds() < until) usleep(10000);
}

void charge_screen_run(void) {
    int fd = open_keys();
    int down = fd >= 0 ? key_state(fd) : -1;
    uint16_t *pixels = NULL;
    int level = battery_get_display_percent();
    if (down < 0 || level < 0) goto done;
    pixels = malloc(480 * 800 * sizeof(*pixels));
    if (!pixels) goto done;
    int limit = saved_limit();
    charge_limiter_poll(limit, true);
    if (!charge_draw(pixels, level)) goto done;
    fb_draw_blit_rgb565(pixels, 480, 800, 480);
    fb_flush();
    charge_screen_reveal();
    bool lit = true;
    long long now = milliseconds(), dark_at = now + 10000;
    long long pressed = down ? now : -1, unplugged = -1, next_level = now + 5000;
    for (;;) {
        now = milliseconds();
        if (down && now - pressed >= 1000) break;
        if (lit && now >= dark_at) {
            lit = false;
            backlight_set_screen_on(false);
        }
        if (now >= 20000) {
            battery_external_power_state_t power = battery_get_external_power_state();
            if (power == BATTERY_EXTERNAL_POWER_DISCONNECTED) {
                if (unplugged < 0) unplugged = now;
                if (now - unplugged >= 6000) {
                    charge_limiter_set_powering_off(true);
                    (void)charge_boot_mark_off();
                    sync();
                    reboot(RB_POWER_OFF);
                    /* A failed poweroff must not restart the screen. */
                    break;
                }
            } else unplugged = -1;
        }
        if (now >= next_level) {
            charge_limiter_poll(limit, false);
            int fresh = battery_get_display_percent();
            if (fresh >= 0 && fresh != level) {
                level = fresh;
                if (!charge_draw(pixels, level)) goto done;
                fb_draw_blit_rgb565(pixels, 480, 800, 480);
                if (lit) fb_flush();
            }
            next_level = now + 5000;
        }
        struct pollfd pfd = { .fd = fd, .events = POLLIN };
        int rc = poll(&pfd, 1, down ? 100 : 1000);
        if (rc < 0) { if (errno == EINTR) continue; break; }
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) break;
        if (!(pfd.revents & POLLIN)) continue;
        struct input_event event;
        ssize_t n;
        while ((n = read(fd, &event, sizeof(event))) == sizeof(event)) {
            now = milliseconds();
            if (event.type == EV_SYN && event.code == SYN_DROPPED) goto done;
            if (event.type != EV_KEY || event.code != KEY_POWER || event.value == 2) continue;
            if (event.value == 1 && !down) { down = 1; pressed = now; }
            else if (event.value == 0 && down) {
                down = 0;
                if (now - pressed >= 1000) goto done;
                lit = !lit;
                if (lit) { fb_flush(); dark_at = now + 10000; }
                backlight_set_screen_on(lit);
            }
        }
        if (n != -1 || (errno != EAGAIN && errno != EINTR)) break;
    }
done:
    free(pixels);
    if (fd >= 0) close(fd);
    (void)charge_boot_mark_running();
}
