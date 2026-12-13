#include "charge_stamp.h"
#include "../../hardware/power/charge_boot.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define STAMP_DIR "/usr/data/.compas"
#define STAMP_PATH STAMP_DIR "/charge_boot_stamp"
#define FIRMWARE_ID "/etc/compas-build-id"
#define BUILD_ID_LEN 32

static bool read_build_id(const char *path, char *out) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    size_t n = fread(out, 1, BUILD_ID_LEN + 1, f);
    bool ok = n == BUILD_ID_LEN && !ferror(f);
    if (fclose(f) != 0) ok = false;
    for (size_t i = 0; ok && i < n; i++)
        ok = (out[i] >= '0' && out[i] <= '9') || (out[i] >= 'a' && out[i] <= 'f');
    out[BUILD_ID_LEN] = '\0';
    return ok;
}

static void save_stamp(const char *build) {
    if (mkdir(STAMP_DIR, 0755) != 0 && errno != EEXIST) return;
    char temp[] = STAMP_PATH ".XXXXXX";
    int fd = mkstemp(temp);
    if (fd < 0) return;
    size_t length = strlen(build);
    bool ok = write(fd, build, length) == (ssize_t)length && fsync(fd) == 0;
    if (close(fd) != 0) ok = false;
    if (ok && rename(temp, STAMP_PATH) == 0) {
        fd = open(STAMP_DIR, O_RDONLY | O_DIRECTORY);
        if (fd >= 0) { (void)fsync(fd); close(fd); }
    } else unlink(temp);
}

bool charge_stamp_matches(void) {
    char build[BUILD_ID_LEN + 1], saved[BUILD_ID_LEN + 1];
    if (read_build_id(FIRMWARE_ID, build)) {
        bool matches = read_build_id(STAMP_PATH, saved) && strcmp(saved, build) == 0;
        if (matches) return true;
        /* Commit the stamp only after the running mark is verified. */
        if (charge_boot_mark_running()) save_stamp(build);
    } else (void)charge_boot_mark_running();
    return false;
}
