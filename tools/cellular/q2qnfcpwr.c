/*
 * q2qnfcpwr (2026-12-09, eSIM): minimal root tool for Android (Magisk) that power-cycles the NXP NFC controller through its
 * own kernel driver (Samsung sec_nfc pn547, /dev/pn547), WITHOUT any NCI traffic, to separate "NFCC powered" from "NFCC
 * initialized" for the eUICC of the NXP combo (modem 'combo_euicc'). Run only with NFC switched off (the HAL has released the
 * device); the caller restores NFC afterwards, which re-initializes the NFCC as usual.
 *   q2qnfcpwr cycle <off_ms>   PN547_SET_PWR 0 (VEN low), sleep off_ms, PN547_SET_PWR 1 (VEN high), close
 *   q2qnfcpwr off | on         one of the two calls
 * ioctl: PN547_SET_PWR = _IOW(PN547_MAGIC 0xE9, 0x01, long) = 0x4008E901 on arm64 (NXP pn5xx / Samsung sec_nfc); if the driver
 * rejects that size (ENOTTY/EINVAL), the 4-byte variant 0x4004E901 is tried. No other ioctl code is ever used. Nothing is read
 * from or written to the NFCC itself (no read()/write() on the device).
 * Build (WSL): aarch64-linux-gnu-gcc -O2 -static -o q2qnfcpwr q2qnfcpwr.c
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define SET_PWR_LONG 0x4008E901UL
#define SET_PWR_INT  0x4004E901UL

static unsigned long g_code = SET_PWR_LONG;

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static int set_pwr(int fd, long v)
{
    int r = ioctl(fd, g_code, v);
    int e = errno;
    printf("%.1f ms ioctl 0x%lx (%ld) -> %d errno %d (%s)\n", now_ms(), g_code, v, r, r ? e : 0, r ? strerror(e) : "ok");
    if (r && (e == ENOTTY || e == EINVAL) && g_code == SET_PWR_LONG) {
        g_code = SET_PWR_INT;
        r = ioctl(fd, g_code, v);
        e = errno;
        printf("%.1f ms ioctl 0x%lx (%ld) -> %d errno %d (%s)\n", now_ms(), g_code, v, r, r ? e : 0, r ? strerror(e) : "ok");
    }
    return r;
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: q2qnfcpwr cycle <off_ms> | off | on\n"); return 2; }
    int fd = open("/dev/pn547", O_RDWR);
    if (fd < 0) { printf("open /dev/pn547 failed: %s\n", strerror(errno)); return 3; }
    printf("%.1f ms open ok\n", now_ms());
    int rc = 0;
    if (!strcmp(argv[1], "cycle")) {
        int off = argc > 2 ? atoi(argv[2]) : 100;
        if (off < 1 || off > 5000) off = 100;
        rc = set_pwr(fd, 0);
        usleep((useconds_t)off * 1000);
        rc |= set_pwr(fd, 1);
    } else if (!strcmp(argv[1], "off")) {
        rc = set_pwr(fd, 0);
    } else if (!strcmp(argv[1], "on")) {
        rc = set_pwr(fd, 1);
    } else {
        fprintf(stderr, "unknown command\n");
        rc = 2;
    }
    close(fd);
    printf("%.1f ms closed rc %d\n", now_ms(), rc);
    return rc ? 1 : 0;
}
