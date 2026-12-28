/* SPDX-License-Identifier: GPL-3.0-only */
/* The SD card on exFAT (builder item SD_EXFAT: FELUCCA_SD_EXFAT=1, full FatFs) on the byte-level card model
 * (tests/sd_card_model.h), an image from a real formatter (tests/fixtures/sd/make_images.sh): a file's folder entry is
 * three records or more, which may lie in two sectors; a power cut between the two leaves it broken. FatFs R0.16 then
 * stopped there and every file after it in the folder was out of reach; ours skips it (ff.c dir_read). A folder that
 * grew was linked to its new cluster before that one was marked the chain's last: cut between, the folder could be read
 * to its end no more, nor grow (ff.c create_chain, fill_last_frag). Here: a file
 * made, grown, renamed and deleted, cut at every block write, at each of the 16 places its entry can start in a
 * sector: the folder's other files all listed, opened and right, a new file still made.
 *   sd_exfat_test EXFAT.img, its clusters of 512 B (folders grow at every 5th file) */
#define FELUCCA_SD_FATFS 1
#include "sd_card_model.h"
#include "storage/sd/sd_mmc.c"
#include "storage/sd/sd_diskio.c"

#define AFTER 6
static FATFS fs __attribute__((aligned(4)));
static FRESULT mount(void) { return f_mount(&fs, "", 1); }

static FRESULT put(const char *path, uint8_t seed, uint32_t n, BYTE mode)
{
    static uint8_t b[6000];
    FIL f;
    UINT k;
    FRESULT r;
    memset(b, seed, sizeof b);
    if ((r = f_open(&f, path, mode | FA_WRITE)) != FR_OK)
        return r;
    if (mode == FA_OPEN_APPEND)
        (void)f_lseek(&f, f_size(&f));
    r = f_write(&f, b, n, &k);
    return r != FR_OK ? r : f_close(&f);
}
static int is(const char *path, uint8_t seed, uint32_t n)
{
    static uint8_t b[6000];
    FIL f;
    UINT k = 0;
    uint32_t i;
    if (f_open(&f, path, FA_READ) != FR_OK)
        return 0;
    if (f_size(&f) != n || f_read(&f, b, n, &k) != FR_OK || k != n)
        return 0;
    for (i = 0; i < n && b[i] == seed; i++)
        ;
    (void)f_close(&f);
    return i == n;
}

/* the folder's files other than the one worked on: made before it (pads) and after it, all there */
static int others(uint32_t pads)
{
    char p[48];
    uint32_t i, seen = 0;
    DIR d;
    FILINFO fi;
    FRESULT r;
    for (i = 0; i < pads + AFTER; i++) {
        snprintf(p, sizeof p, "T/%s%02u", i < pads ? "pad" : "zz", (unsigned)i);
        if (!is(p, (uint8_t)(i + 1u), 40u + i))
            return 0;
    }
    if (f_opendir(&d, "T") != FR_OK)
        return 0;
    while ((r = f_readdir(&d, &fi)) == FR_OK && fi.fname[0])
        seen += !strncmp(fi.fname, "pad", 3) || !strncmp(fi.fname, "zz", 2);
    (void)f_closedir(&d);
    return r == FR_OK && seen == pads + AFTER;       /* (read to its end, no error there) */
}

enum { MAKE, GROW, RENAME, REMOVE, NOPS };
static const char *const OP[NOPS] = {"made", "grown", "renamed", "deleted"};
static FRESULT work(int op)
{
    switch (op) {
    case MAKE: return put("T/new", 0xA5, 5000, FA_CREATE_NEW);
    case GROW: return put("T/mid", 0x5A, 5000, FA_OPEN_APPEND);
    case RENAME: return f_rename("T/mid", "T/moved");
    default: return f_unlink("T/mid");
    }
}

static void cuts(const char *what, uint8_t *img, uint32_t sectors, const uint8_t *fresh)
{
    uint32_t pads, i;
    char p[48];
    uint8_t *snap = malloc((size_t)sectors * 512u);
    int op;
    long k, total, ncut = 0;
    for (op = 0; op < NOPS; op++) {
        int lost = 0, stuck = 0, half = 0;
        for (pads = 0; pads < 16u; pads++) {         /* (3 records an entry set: 16 files, every start in a sector) */
            memcpy(img, fresh, (size_t)sectors * 512u);
            card_power_on();
            CHECK(mount() == FR_OK && f_mkdir("T") == FR_OK, "%s: the folder", what);
            for (i = 0; i < pads + AFTER; i++) {
                if (i == pads)
                    CHECK(put("T/mid", 0x33, 1000, FA_CREATE_NEW) == FR_OK, "%s: mid", what);
                snprintf(p, sizeof p, "T/%s%02u", i < pads ? "pad" : "zz", (unsigned)i);
                CHECK(put(p, (uint8_t)(i + 1u), 40u + i, FA_CREATE_NEW) == FR_OK, "%s: %s", what, p);
            }
            memcpy(snap, img, (size_t)sectors * 512u);
            k = C.writes;
            CHECK(work(op) == FR_OK && others(pads), "%s: %s, no cut", what, OP[op]);
            total = C.writes - k;
            for (k = 0; k < total; k++, ncut++) {
                memcpy(img, snap, (size_t)sectors * 512u);
                card_power_on();
                if (mount() != FR_OK) { lost++; continue; }
                C.cut_at = C.writes + k;
                (void)work(op);
                card_power_on();
                if (mount() != FR_OK || !others(pads))
                    lost++;
                if (op == RENAME && !is("T/mid", 0x33, 1000) && !is("T/moved", 0x33, 1000))
                    half++;                          /* (a rename: the file under one name or the other, always) */
                for (i = 0; i < 12u; i++) {          /* (the folder grows on: two clusters of 512 B and more) */
                    snprintf(p, sizeof p, "T/later%02u", (unsigned)i);
                    if (put(p, 0x77, 700, FA_CREATE_NEW) != FR_OK || !is(p, 0x77, 700))
                        break;
                }
                if (i < 12u || !others(pads))
                    stuck++;
            }
        }
        CHECK(lost == 0, "%s: a file %s, cut: %d cuts left other files out of reach", what, OP[op], lost);
        CHECK(half == 0, "%s: a file %s, cut: %d cuts left it under no name", what, OP[op], half);
        CHECK(stuck == 0, "%s: a file %s, cut: %d cuts left the folder unable to take a file", what, OP[op], stuck);
    }
    printf("sd_exfat_test: %s: %ld power cuts\n", what, ncut);
    free(snap);
}

int main(int argc, char **argv)
{
    uint32_t n;
    uint8_t *img, *fresh;
    if (argc < 2) { printf("usage: sd_exfat_test EXFAT.img\n"); return 2; }
    img = load(argv[1], &n);
    fresh = malloc((size_t)n * 512u);
    memcpy(fresh, img, (size_t)n * 512u);
    card(img, n, 0, 1, 1, 0);
    CHECK(mount() == FR_OK && fs.fs_type == FS_EXFAT, "an exFAT card, no partition table");
    cuts("SDXC exFAT", img, n, fresh);
    CHECK(C.lcd_bad == 0 && C.crc_refused == 0, "LCD bytes %ld, CRC refusals %ld", C.lcd_bad, C.crc_refused);
    printf("sd_exfat_test: %d checks, %d failed\n", checks, fails);
    free(img); free(fresh);
    return fails ? 1 : 0;
}
