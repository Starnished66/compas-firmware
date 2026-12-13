/* One-shot Linux init splash. Keep this independent of the full loader: init
 * can run it before SD setup and let its own stock screen remain on failure. */
#include "../display/fb_draw.h"
#include "../install/internal_storage.h"
#include "../../hardware/input/input_device_utils.h"
#include "../../hardware/power/pmic_reg.h"
#if BOARD_R1_HARDWARE
#include "../../hardware/power/charge_boot.h"
#include "charge_screen.h"
#include "charge_stamp.h"
#endif

#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define PMIC_BUS "/dev/i2c-0"
#define PMIC_ADDR 0x34
#define PMIC_BUFFER_FIRST 0x04
#if BOARD_R1_HARDWARE
#define PMIC_BUFFER_LAST 0x06
#else
#define PMIC_BUFFER_LAST 0x07
#endif

int early_splash_run(void) {
    char reason[96];

    /* A stale /usr/data mount must never be used for user-provided content. */
    if (!internal_storage_ready(reason, sizeof(reason))) {
#if BOARD_R1_HARDWARE
        (void)charge_boot_mark_running();
#endif
        return 1;
    }
#if BOARD_R1_HARDWARE
    bool charge = charge_stamp_matches() && charge_boot_begin();
#endif
    if (!fb_open()) {
#if BOARD_R1_HARDWARE
        (void)charge_boot_mark_running();
#endif
        return 1;
    }
#if BOARD_R1_HARDWARE
    if (charge) charge_screen_run();
#endif

    const bool drawn = fb_draw_startup_background();
    if (drawn) fb_flush();
#if BOARD_R1_HARDWARE
    if (charge) charge_screen_reveal();
#endif
    fb_close();
    return drawn ? 0 : 1;
}

/* Parses a register number or value ("0x07" or "7"), 0..255. */
static bool parse_byte(const char * text, uint8_t * out) {
    char * end;
    long v = strtol(text, &end, 0);
    if (end == text || *end != '\0' || v < 0 || v > 0xFF) return false;
    *out = (uint8_t) v;
    return true;
}

/* --pmic-get REG / --pmic-set REG VAL for tests over adb. */
static int pmic_command(int argc, char ** argv) {
    uint8_t reg, value;
    const bool set = strcmp(argv[1], "--pmic-set") == 0;
    if (!set && strcmp(argv[1], "--pmic-get") != 0) return early_splash_run();
    if (argc != (set ? 4 : 3) || !parse_byte(argv[2], &reg) || (set && !parse_byte(argv[3], &value))) {
        fprintf(stderr, "usage: %s --pmic-get REG | --pmic-set REG VAL\n", argv[0]);
        return 2;
    }
    if (set) {
        if (reg < PMIC_BUFFER_FIRST || reg > PMIC_BUFFER_LAST) {
            fprintf(stderr, "only registers 0x%02X to 0x%02X may be written\n", PMIC_BUFFER_FIRST,
                    PMIC_BUFFER_LAST);
            return 2;
        }
        if (!pmic_reg_write(PMIC_BUS, PMIC_ADDR, reg, value)) {
            fprintf(stderr, "write failed\n");
            return 1;
        }
    }
    if (!pmic_reg_read(PMIC_BUS, PMIC_ADDR, reg, &value)) {
        fprintf(stderr, "read failed\n");
        return 1;
    }
    printf("0x%02X\n", value);
    return 0;
}

#ifndef EARLY_SPLASH_NO_MAIN
int main(int argc, char ** argv) {
    if (argc > 1) return pmic_command(argc, argv);
    return early_splash_run();
}
#endif
