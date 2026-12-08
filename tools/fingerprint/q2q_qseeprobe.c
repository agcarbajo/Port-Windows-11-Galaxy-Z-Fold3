/* SPDX-License-Identifier: GPL-2.0-only
 * q2q_qseeprobe (2026-12-08, fingerprint RNG reference on Android, trial fpr-android): own code.
 *
 * Question: on the same phone under Android, does QTEE randomness work? Under our Windows chain securefp cmd 19
 * (generate_challenge -> rand_bytes -> qsee_prng_getdata = QTEE CPRNG UID 0x11) returns 0x33, and the skeymast -> authhat
 * encapsulated key (cmd 0x203, QTEE UID 0x15) is byte-identical in 37 calls over 9 boots. Here we send the same
 * requests the Windows tools send (src/q2qfpadapter/q2qfp_gk.c FpGenerateChallenge, q2qfp_key.c steps 1-3), N times,
 * and print the nonce / a digest of each blob. Varying here + constant on Windows = the chain breaks QTEE randomness.
 *
 * Transport = the kernel qseecom driver, as libQSEEComAPI does it (LineageOS sm8350 5.4 qseecom.c, read):
 *   open /dev/qseecom -> SET_MEM_PARAM (dma-buf from ION heap 'qsecom', mmapped) -> APP_LOADED_QUERY(name):
 *   -EEXIST + app_id = the TA is already loaded (the HAL's instance), our fd takes one reference (ref_cnt++), and
 *   close() only drops that reference (qseecom_unload_app unloads only at ref_cnt 0) -> the HAL keeps its TA.
 *   SEND_CMD with request and response inside the shared buffer.
 * Nothing is loaded unless --load DIR is given AND the TA is not loaded (then it is loaded from DIR/<name>.mdt + .bNN
 * in Linux form and unloaded again when we close). The fingerprint service is not stopped, no template or /efs file is
 * touched; securefp only gets cmd 19 (sets a challenge the HAL regenerates before every enroll).
 * v2: cmd 19 with the lengths the TA handler demands (request 0x40, response 0x80; --c19 to override).
 * Static aarch64 binary (glibc, no bionic): adb push to /data/local/tmp, run as root (su).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

/* ---- qseecom UAPI (include/uapi/linux/qseecom.h, sm8350 5.4) ---- */
#define MAX_APP_NAME_SIZE 64
struct qseecom_send_cmd_req { void *cmd_req_buf; unsigned int cmd_req_len; void *resp_buf; unsigned int resp_len; };
struct qseecom_load_img_req { uint32_t mdt_len; uint32_t img_len; int32_t ifd_data_fd; char img_name[MAX_APP_NAME_SIZE];
                              uint32_t app_arch; uint32_t app_id; };
struct qseecom_set_sb_mem_param_req { int32_t ifd_data_fd; void *virt_sb_base; uint32_t sb_len; };
struct qseecom_qseos_app_load_query { char app_name[MAX_APP_NAME_SIZE]; uint32_t app_id; uint32_t app_arch; };
#define QSEECOM_IOC_MAGIC 0x97
#define QSEECOM_IOCTL_SEND_CMD_REQ         _IOWR(QSEECOM_IOC_MAGIC, 3, struct qseecom_send_cmd_req)
#define QSEECOM_IOCTL_LOAD_APP_REQ         _IOWR(QSEECOM_IOC_MAGIC, 7, struct qseecom_load_img_req)
#define QSEECOM_IOCTL_SET_MEM_PARAM_REQ    _IOWR(QSEECOM_IOC_MAGIC, 8, struct qseecom_set_sb_mem_param_req)
#define QSEECOM_IOCTL_APP_LOADED_QUERY_REQ _IOWR(QSEECOM_IOC_MAGIC, 15, struct qseecom_qseos_app_load_query)

/* ---- ION (uapi/linux/ion.h, msm_ion_ids.h) and DMA-BUF heaps ---- */
struct ion_allocation_data { uint64_t len; uint32_t heap_id_mask; uint32_t flags; uint32_t fd; uint32_t unused; };
#define ION_IOC_ALLOC _IOWR('I', 0, struct ion_allocation_data)
#define ION_QSECOM_TA_HEAP_ID (1u << 1)
#define ION_QSECOM_HEAP_ID    (1u << 7)
#define ION_FLAG_CACHED       1u
struct dma_heap_allocation_data { uint64_t len; uint32_t fd; uint32_t fd_flags; uint64_t heap_flags; };
#define DMA_HEAP_IOCTL_ALLOC _IOWR('H', 0x0, struct dma_heap_allocation_data)

#define SB_LEN 0x30000u

typedef struct {
    const char *name;
    int qfd, bfd;
    uint8_t *sb;
    uint32_t app_id, app_arch;
    int loaded_by_us;
} TA;

static int alloc_dmabuf(size_t len, uint32_t ion_heap, const char *tag)
{
    static const char *heaps[] = { "/dev/dma_heap/qcom,qseecom", "/dev/dma_heap/qcom,qseecom-ta", NULL };
    int fd = open("/dev/ion", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        uint32_t flags[2] = { 0, ION_FLAG_CACHED };
        for (int i = 0; i < 2; i++) {
            struct ion_allocation_data d = { .len = len, .heap_id_mask = ion_heap, .flags = flags[i] };
            if (ioctl(fd, ION_IOC_ALLOC, &d) == 0) {
                printf("mem: %s ion heap 0x%x flags %u len 0x%zx -> fd %u\n", tag, ion_heap, flags[i], len, d.fd);
                close(fd);
                return (int)d.fd;
            }
            printf("mem: %s ion heap 0x%x flags %u failed errno %d\n", tag, ion_heap, flags[i], errno);
        }
        close(fd);
    } else {
        printf("mem: /dev/ion open errno %d\n", errno);
    }
    for (int i = 0; heaps[i]; i++) {
        int h = open(heaps[i], O_RDONLY | O_CLOEXEC);
        if (h < 0) { printf("mem: %s open errno %d\n", heaps[i], errno); continue; }
        struct dma_heap_allocation_data d = { .len = len, .fd_flags = O_RDWR | O_CLOEXEC };
        int r = ioctl(h, DMA_HEAP_IOCTL_ALLOC, &d);
        close(h);
        if (r == 0) { printf("mem: %s %s len 0x%zx -> fd %u\n", tag, heaps[i], len, d.fd); return (int)d.fd; }
        printf("mem: %s %s alloc errno %d\n", tag, heaps[i], errno);
    }
    return -1;
}

static uint8_t *read_file(const char *path, size_t *len)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0) { if (fd >= 0) close(fd); return NULL; }
    uint8_t *p = malloc(st.st_size ? st.st_size : 1);
    size_t got = 0;
    while (p && got < (size_t)st.st_size) {
        ssize_t n = read(fd, p + got, st.st_size - got);
        if (n <= 0) { free(p); p = NULL; break; }
        got += n;
    }
    close(fd);
    *len = got;
    return p;
}

/* Linux form, as qseecom/libQSEEComAPI: <name>.mdt followed by <name>.b00 .. bNN, mdt_len = size of the .mdt. */
static int load_ta(TA *t, const char *dir)
{
    char path[512];
    size_t mlen = 0, total, n;
    snprintf(path, sizeof(path), "%s/%s.mdt", dir, t->name);
    uint8_t *mdt = read_file(path, &mlen);
    if (!mdt || mlen < 0x40 || memcmp(mdt, "\x7f" "ELF", 4)) { printf("%s: load: %s unreadable\n", t->name, path); free(mdt); return -1; }
    total = mlen;
    for (int i = 0; i < 100; i++) {
        struct stat st;
        snprintf(path, sizeof(path), "%s/%s.b%02d", dir, t->name, i);
        if (stat(path, &st) != 0) break;
        total += st.st_size;
    }
    int ifd = alloc_dmabuf((total + 0xfff) & ~0xfffu, ION_QSECOM_TA_HEAP_ID, "image");
    if (ifd < 0) ifd = alloc_dmabuf((total + 0xfff) & ~0xfffu, ION_QSECOM_HEAP_ID, "image");
    if (ifd < 0) { free(mdt); return -1; }
    uint8_t *img = mmap(NULL, (total + 0xfff) & ~0xfffu, PROT_READ | PROT_WRITE, MAP_SHARED, ifd, 0);
    if (img == MAP_FAILED) { printf("%s: load: mmap errno %d\n", t->name, errno); close(ifd); free(mdt); return -1; }
    memcpy(img, mdt, mlen);
    size_t off = mlen;
    for (int i = 0; i < 100; i++) {
        snprintf(path, sizeof(path), "%s/%s.b%02d", dir, t->name, i);
        uint8_t *b = read_file(path, &n);
        if (!b) break;
        memcpy(img + off, b, n);
        off += n;
        free(b);
    }
    struct qseecom_load_img_req r;
    memset(&r, 0, sizeof(r));
    r.mdt_len = (uint32_t)mlen;
    r.img_len = (uint32_t)off;
    r.ifd_data_fd = ifd;
    strncpy(r.img_name, t->name, MAX_APP_NAME_SIZE - 1);
    r.app_arch = mdt[4];
    int rc = ioctl(t->qfd, QSEECOM_IOCTL_LOAD_APP_REQ, &r);
    printf("%s: LOAD_APP mdt_len %u img_len %u arch %u -> rc %d errno %d app_id %u\n", t->name, r.mdt_len, r.img_len,
           r.app_arch, rc, rc ? errno : 0, r.app_id);
    munmap(img, (total + 0xfff) & ~0xfffu);
    close(ifd);
    free(mdt);
    if (rc == 0 && r.app_id) { t->app_id = r.app_id; t->app_arch = r.app_arch; t->loaded_by_us = 1; return 0; }
    return -1;
}

static int open_ta(TA *t, const char *loaddir)
{
    t->qfd = open("/dev/qseecom", O_RDWR | O_CLOEXEC);
    if (t->qfd < 0) { printf("%s: open /dev/qseecom errno %d\n", t->name, errno); return -1; }
    t->bfd = alloc_dmabuf(SB_LEN, ION_QSECOM_HEAP_ID, t->name);
    if (t->bfd < 0) return -1;
    t->sb = mmap(NULL, SB_LEN, PROT_READ | PROT_WRITE, MAP_SHARED, t->bfd, 0);
    if (t->sb == MAP_FAILED) { printf("%s: mmap errno %d\n", t->name, errno); t->sb = NULL; return -1; }
    struct qseecom_set_sb_mem_param_req m = { .ifd_data_fd = t->bfd, .virt_sb_base = t->sb, .sb_len = SB_LEN };
    int rc = ioctl(t->qfd, QSEECOM_IOCTL_SET_MEM_PARAM_REQ, &m);
    printf("%s: SET_MEM_PARAM rc %d errno %d\n", t->name, rc, rc ? errno : 0);
    if (rc) return -1;
    struct qseecom_qseos_app_load_query q;
    memset(&q, 0, sizeof(q));
    strncpy(q.app_name, t->name, MAX_APP_NAME_SIZE - 1);
    rc = ioctl(t->qfd, QSEECOM_IOCTL_APP_LOADED_QUERY_REQ, &q);
    int err = rc ? errno : 0;
    printf("%s: APP_LOADED_QUERY rc %d errno %d app_id %u arch %u\n", t->name, rc, err, q.app_id, q.app_arch);
    if (rc && err == EEXIST && q.app_id) { t->app_id = q.app_id; t->app_arch = q.app_arch; return 0; }
    if (rc == 0 && loaddir) return load_ta(t, loaddir);
    printf("%s: not loaded (no --load): skipped\n", t->name);
    return -1;
}

static void close_ta(TA *t)
{
    if (t->sb) munmap(t->sb, SB_LEN);
    if (t->bfd >= 0) close(t->bfd);
    if (t->qfd >= 0) close(t->qfd);      /* drops only our reference (or unloads what we loaded ourselves) */
    t->sb = NULL; t->bfd = t->qfd = -1;
}

static int send(TA *t, uint32_t reqlen, uint32_t rsplen, uint8_t **req, uint8_t **rsp)
{
    uint32_t roff = (reqlen + 0x3f) & ~0x3fu;
    if (roff + rsplen > SB_LEN) return -EINVAL;
    *req = t->sb;
    *rsp = t->sb + roff;
    struct qseecom_send_cmd_req c = { .cmd_req_buf = *req, .cmd_req_len = reqlen, .resp_buf = *rsp, .resp_len = rsplen };
    int rc = ioctl(t->qfd, QSEECOM_IOCTL_SEND_CMD_REQ, &c);
    return rc ? -errno : 0;
}

static void hex(const char *tag, const uint8_t *p, size_t n)
{
    printf("%s:", tag);
    for (size_t i = 0; i + 4 <= n; i += 4) printf(" %08x", *(const uint32_t *)(p + i));
    printf("\n");
}

static uint64_t fnv(const uint8_t *p, size_t n)
{
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001b3ull; }
    return h;
}

int main(int argc, char **argv)
{
    const char *loaddir = NULL;
    int rounds = 4, chain = 1;
    uint32_t c19req = 0x40, c19rsp = 0x80;      /* securefp handler 0x4360 rejects any other length with 0x33 */
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--load") && i + 1 < argc) loaddir = argv[++i];
        else if (!strcmp(argv[i], "--n") && i + 1 < argc) rounds = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--no-chain")) chain = 0;
        else if (!strcmp(argv[i], "--c19") && i + 2 < argc) { c19req = strtoul(argv[++i], NULL, 0); c19rsp = strtoul(argv[++i], NULL, 0); }
        else { fprintf(stderr, "usage: %s [--n N] [--no-chain] [--load DIR]\n", argv[0]); return 2; }
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    printf("q2q_qseeprobe v2 rounds %d chain %d load %s uid %d\n", rounds, chain, loaddir ? loaddir : "-", (int)getuid());

    /* 1. securefp cmd 19 (generate_challenge), as FpGenerateChallenge: request/response 0xa0c0, [0]=19, [8]=param. */
    TA fp = { .name = "securefp", .qfd = -1, .bfd = -1 };
    if (open_ta(&fp, loaddir) == 0) {
        for (int r = 0; r < rounds; r++) {
            for (uint32_t param = 0; param <= 1; param++) {
                uint8_t *req, *rsp;
                memset(fp.sb, 0, SB_LEN);
                *(uint32_t *)fp.sb = 19;
                *(uint32_t *)(fp.sb + 8) = param;
                int rc = send(&fp, c19req, c19rsp, &req, &rsp);
                printf("cmd19 len 0x%x/0x%x round %d param %u rc %d status 0x%x challenge8 %016llx challengeC %016llx\n", c19req, c19rsp, r, param, rc,
                       *(uint32_t *)(rsp + 4), (unsigned long long)*(uint64_t *)(rsp + 8),
                       (unsigned long long)*(uint64_t *)(rsp + 0xc));
                hex("cmd19 rsp", rsp, 0x30);
            }
        }
    }
    close_ta(&fp);

    if (chain) {
        /* 2. skeymast 0x203 (encap key for authhat), as q2qfp_key.c step 1; 3. authhat decap (1) + encap for sensor (2). */
        TA skm = { .name = "skeymast", .qfd = -1, .bfd = -1 };
        TA ah = { .name = "authhat", .qfd = -1, .bfd = -1 };
        int okskm = open_ta(&skm, loaddir) == 0;
        int okah = okskm && open_ta(&ah, loaddir) == 0;
        for (int r = 0; okskm && r < rounds; r++) {
            uint8_t *req, *rsp, blob[0x400];
            memset(skm.sb, 0, SB_LEN);
            *(uint32_t *)(skm.sb + 0) = 0x203;
            *(uint32_t *)(skm.sb + 4) = 8;
            *(uint32_t *)(skm.sb + 8) = 0xa000;
            memcpy(skm.sb + 0x10, "authhat", 8);
            int rc = send(&skm, 0x14080, 0x40, &req, &rsp);
            uint32_t n = *(uint32_t *)(req + 8), status = *(uint32_t *)(req + 0xc);
            printf("skm0x203 round %d rc %d len %u status 0x%x digest %016llx\n", r, rc, n, status,
                   (unsigned long long)(n && n <= 0x400 ? fnv(req + 0xa010, n) : 0));
            hex("skm0x203 blob[0..63]", req + 0xa010, 0x40);
            if (rc || status || !n || n > 0x3e8 || !okah) continue;
            memcpy(blob, req + 0xa010, n);
            memset(ah.sb, 0, SB_LEN);
            *(uint32_t *)ah.sb = 1;
            memcpy(ah.sb + 4, blob, n);
            *(uint32_t *)(ah.sb + 0x3ec) = n;
            rc = send(&ah, 0x400, 0x40, &req, &rsp);
            printf("authhat decap round %d rc %d ret 0x%x\n", r, rc, *(uint32_t *)rsp);
            if (rc || *(uint32_t *)rsp) continue;
            memset(ah.sb, 0, SB_LEN);
            *(uint32_t *)ah.sb = 2;
            *(uint32_t *)(ah.sb + 4) = 1;
            rc = send(&ah, 0x40, 0x400, &req, &rsp);
            n = *(uint32_t *)(rsp + 0x3e8);
            printf("authhat encap(1) round %d rc %d len %u ret 0x%x digest %016llx\n", r, rc, n, *(uint32_t *)(rsp + 0x3ec),
                   (unsigned long long)(n && n <= 0x3e8 ? fnv(rsp, n) : 0));
            hex("authhat encap blob[0..63]", rsp, 0x40);
        }
        close_ta(&ah);
        close_ta(&skm);
    }
    printf("q2q_qseeprobe done\n");
    return 0;
}
