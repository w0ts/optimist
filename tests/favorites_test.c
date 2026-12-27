/* SPDX-License-Identifier: GPL-3.0-only */
/* Favorites (FELUCCA_FAVORITES; Felucca 1.6's marked presets, ported): the store (core/favorites.c) and how the settings
 * record keeps it (storage/persist_rec.c persist_t / persist_upgrade, which project.c reads at power-on):
 *   store     a factory sound is marked by its engine's UID and its name (stable over builds that leave engines out),
 *             a user preset by its slot; marking twice or clearing twice changes nothing; the 65th factory mark is
 *             refused (FULL), user marks are 32 of their own; an unknown slot is refused
 *   record    the favorites are the LAST field of the settings record: a record written before them (any build's
 *             length) reads whole, with no favorites and every other field as saved; a record with them reads them
 *             back; a build without them reads the same record as its own (its prefix), the BLE fields included
 *   flash     the settings object round trip through storage.c (A / B sectors 0xFC000 / 0xFD000), nothing written
 *             anywhere else
 * Exit status: the number of failed checks. Run by tests/run_tests.sh. */
#define FELUCCA_ARRANGER 1
#define FELUCCA_FLASH 1
#ifndef FELUCCA_SL24_SAFE
#define FELUCCA_SL24_SAFE 1
#endif
#define FELUCCA_UP_FM6 1
#if FELUCCA_BLE                                     /* (midi_ble.c's realtime out, stood in: clock_out.c clko_emit through seq.c; none listens here) */
#include <stdint.h>
static int ble_rt_on(void) { return 0; }
static void ble_rt_push(uint32_t due, uint32_t pkt) { (void)due, (void)pkt; }
static void ble_rt_drop_after(uint32_t t, uint32_t pkt) { (void)t, (void)pkt; }
#endif
#define main hostsim_main
#include "hostsim.c"
#undef main
#define PROJ_HOST 1
static uint32_t trk_def_engine(uint32_t i) { static const uint8_t E[NPART] = {0, 1, 3}; return i < NPART ? E[i] : 0u; }
#include "../firmware/src/storage/project.c"

static uint8_t nor[0x100000];
static uint32_t prog_lo = 0xFFFFFFFFu, prog_hi;
static int st_read(uint32_t off, void *dst, uint32_t n) { memcpy(dst, nor + off, n); return 0; }
static int st_erase(uint32_t off) { memset(nor + off, 0xFF, 4096); return 0; }
static int st_prog(uint32_t off, const void *src, uint32_t n)
{
    uint32_t i;
    prog_lo = off < prog_lo ? off : prog_lo;
    prog_hi = off + n > prog_hi ? off + n : prog_hi;
    for (i = 0; i < n; i++)
        nor[off + i] &= ((const uint8_t *)src)[i];
    return 0;
}
#include "../firmware/src/storage/storage.c"
static union {
    project_t cur;
    uint8_t v8[PROJ_V8_N];
    uint8_t rec[SEC_REC_N];
    uint8_t sl24[3840];
} proj_tmp;
#include "../firmware/src/storage/drum_store.c"
static struct { int force, redraw; } ui;   /* (redraw: sections.c since LCD_DIRTY went, 26c6b7ac) */
static uint8_t sync_reload;
static void song_backup(void) {}
static void song_restore(void) {}
static void ui_message(const char *m) { (void)m; }
static uint8_t flash_ok = 1;
static uint16_t sec_dirty;
static uint8_t song_dirty, settings_saved;
static void settings_save(void) { settings_saved++; }
static void project_apply(const project_t *p, const dlrec_t *d) { proj_apply(p, d, 1); }
#include "../firmware/src/storage/sections/sections.c"   /* (and sl24_guard.c: sl_word_in) */
#include <stddef.h>
#define PANEL_MAGIC 0x50414E35u                     /* (ui/panel.c's table, the record's field: its type, not the UI) */
typedef struct {
    uint32_t magic;
    uint8_t btn[14];
    uint8_t enc[7];
    int8_t dir[7];
} panel_t;
#if FELUCCA_BLE                                     /* (the BLE fields persist_t carries: their sizes, as ble_store_test.c has them) */
#ifndef BLE_RF_COPY_SIZE
#define BLE_RF_COPY_SIZE 100u
#endif
#ifndef BLE_BOND_SIZE
#define BLE_BOND_SIZE 28u
#endif
#ifndef BLE_DEV_STORE_SIZE
#define BLE_DEV_STORE_SIZE 70u
#endif
#endif
#include "../firmware/src/storage/persist_rec.c"
#if FELUCCA_LINK
static uint8_t sync_boot = SYNC_AUTO;               /* (storage/settings_word.c's: project.c's flash part, which has it, is not in PROJ_HOST) */
#endif
#include "../firmware/src/storage/persist_ext.c"    /* persist_ext_* / persist_ofs_* (project.c includes it outside PROJ_HOST) */

#if FELUCCA_BLE
void ble_midi_out(uint32_t pkt) { (void)pkt; }   /* (the sequencer's BLE out: the radio is not here) */
#endif
static int bad;
static void check(const char *what, int ok)
{
    printf("favorites: %-110s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

static void t_store(void)
{
    uint32_t i;
    char nm[16];
    memset(&fav, 0, sizeof fav);
    check("the store is a mark, 64 hashes and the user mask: 136 B", sizeof(fav_t) == 136u && FAV_N == 64u);
    check("a mark is nonzero (0 is an empty place), and differs by engine and by name",
          fav_hash(1, "RHODES") != 0 && fav_hash(1, "RHODES") != fav_hash(2, "RHODES") &&
          fav_hash(1, "RHODES") != fav_hash(1, "WURLI"));
    check("nothing is marked at first", !fav_has(1, "RHODES") && !fav_count());
    check("mark: changed (1), marked, counted", fav_set(1, "RHODES", 1) == 1 && fav_has(1, "RHODES") && fav_count() == 1u);
    check("mark again: no change (0), still one", fav_set(1, "RHODES", 1) == 0 && fav_count() == 1u);
    check("the same name of another engine is not marked", !fav_has(2, "RHODES"));
    check("clear: changed (1), gone; clear again: no change", fav_set(1, "RHODES", 0) == 1 && !fav_has(1, "RHODES") &&
          fav_set(1, "RHODES", 0) == 0 && !fav_count());
    check("clear keeps the others (the list stays packed)",
          fav_set(1, "A", 1) == 1 && fav_set(1, "B", 1) == 1 && fav_set(1, "C", 1) == 1 && fav_set(1, "B", 0) == 1 &&
          fav_has(1, "A") && !fav_has(1, "B") && fav_has(1, "C") && fav_count() == 2u);
    memset(&fav, 0, sizeof fav);
    for (i = 0; i < FAV_N; i++) {
        nm[0] = 'N', nm[1] = (char)('0' + i / 10u), nm[2] = (char)('0' + i % 10u), nm[3] = 0;
        if (fav_set(3, nm, 1) != 1)
            break;
    }
    check("64 marks fit", i == FAV_N && fav_count() == FAV_N);
    check("the 65th is refused (FULL: -1), nothing changed", fav_set(3, "NEW", 1) == -1 && !fav_has(3, "NEW") && fav_count() == FAV_N);
    check("a clear then makes room again", fav_set(3, "N00", 0) == 1 && fav_set(3, "NEW", 1) == 1 && fav_has(3, "NEW"));
    memset(&fav, 0, sizeof fav);
    check("user slot 5: marked, changed (1); again 0; slot 31 the last; slot 32 refused (0), not marked",
          fav_user_set(5, 1) == 1 && fav_user_has(5) && fav_user_set(5, 1) == 0 && fav_user_set(31, 1) == 1 &&
          fav_user_has(31) && fav_user_set(UP_SLOTS, 1) == 0 && !fav_user_has(UP_SLOTS));
    check("the user marks do not take factory places", fav_count() == 0u && !fav_has(0, "INIT"));
    check("clearing a user slot", fav_user_set(5, 0) == 1 && !fav_user_has(5) && fav_user_has(31));
    check("an erased user preset loses its mark (fav_user_drop)", (fav_user_drop(31), !fav_user_has(31)));
}

/* a record as a build before the favorites wrote it: n bytes of recognisable values */
static void fill(persist_v3_t *p, uint32_t seed)
{
    uint8_t *b = (uint8_t *)p;
    uint32_t i;
    for (i = 0; i < sizeof *p; i++)
        b[i] = (uint8_t)(i * 7u + seed);
    memset(&p->panel, 0, sizeof p->panel);
    p->panel.magic = PANEL_MAGIC;
    p->magic = PERSIST_MAGIC;
    p->view = 1;
    p->spare = 0;                                  /* (as written: never SLOOP's kit header) */
    p->bp23 = 0x01A5C3E1u;
    memset(&p->arrangement, 0, sizeof p->arrangement);
}

static void t_record(void)
{
    persist_v3_t p, q;
    persist_t c;                                   /* (the record converted to PER4: what the build then reads) */
    int n, r;
    uint32_t off = (uint32_t)offsetof(persist_v3_t, fav);
    fill(&p, 3);
    q = p;
#if FELUCCA_USB_AUDIO
    check("the favorites are the record's last field but the USB routing", off + sizeof(fav_t) == offsetof(persist_v3_t, ua_src));
#elif FELUCCA_BT_UI
    check("the favorites are the record's last field but Bluetooth's (op_bt.c)", off + sizeof(fav_t) == offsetof(persist_v3_t, bt_rec));
#else
    check("the favorites are the record's last field", off + sizeof(fav_t) == sizeof(persist_v3_t));
#endif
    check("... and the record still fits a sector and stays below SLOOP 2.5's (checked at build)", sizeof(persist_v3_t) <= ST_PAYLOAD_MAX);

    /* a record a build before the favorites wrote: its length is the offset of fav */
    memset(&p.fav, 0xA5, sizeof p.fav);            /* (what st_load leaves past n: not zeroed) */
    r = persist_upgrade(&p, (int)off);
    check("a record from before the favorites reads whole (length = the new record's)", r == (int)sizeof p);
    check("... its settings word, view, palette, panel and magic as saved",
          p.bp23 == q.bp23 && p.view == q.view && p.palette == q.palette && p.magic == q.magic && p.panel.magic == PANEL_MAGIC &&
          p.zoom == q.zoom && p.lowcut == q.lowcut && p.spare == q.spare);
#if FELUCCA_BLE
    check("... the BLE address, trims, bond and device store kept as saved",
          !memcmp(p.ble_addr, q.ble_addr, sizeof p.ble_addr) && !memcmp(p.ble_rf, q.ble_rf, sizeof p.ble_rf) &&
          !memcmp(p.ble_bond, q.ble_bond, sizeof p.ble_bond) && !memcmp(p.ble_dev, q.ble_dev, sizeof p.ble_dev));
#endif
    check("... and no favorites", !memcmp(&p.fav, &(fav_t){0}, sizeof p.fav));

    /* a record with favorites */
    memset(&fav, 0, sizeof fav);
    fav_set(1, "RHODES", 1), fav_set(4, "GRAND PNO", 1), fav_user_set(7, 1);
    fill(&p, 11);
    p.fav = fav, p.fav.mark = FAV_MARK;            /* (as a PER3 build saved them) */
    q = p;
    r = persist_upgrade(&p, (int)sizeof p);
    check("a full record keeps its length and everything in it", r == (int)sizeof p && !memcmp(&p, &q, sizeof p));
    memset(&fav, 0, sizeof fav);
    persist_from_v3(&c, &p), persist_fav_load(&c);
    check("... the favorites load back from it", fav_has(1, "RHODES") && fav_has(4, "GRAND PNO") && fav_user_has(7) && fav_count() == 2u);

    /* a record whose tail is another layout (a BLE build's address and trims where a build without BLE has the favorites) */
    fill(&p, 13);
    memset(&fav, 0, sizeof fav);
    fav_set(5, "X", 1);
    persist_from_v3(&c, &p), persist_fav_load(&c);
    check("bytes of another layout in the tail are no favorites (no mark): the store is cleared", !fav_count() && !fav.user);

    /* a record saved before VIEW: still short (accepted as it was), no favorites */
    fill(&p, 5);
    memset(&p.fav, 0xA5, sizeof p.fav);
    r = persist_upgrade(&p, PERSIST_NO_VIEW);
    memset(&fav, 0, sizeof fav);
    persist_from_v3(&c, &p), persist_fav_load(&c);
    check("a record from before VIEW: as before (its short length), no favorites", r == PERSIST_NO_VIEW && !fav_count() && !fav.user);
#if FELUCCA_BLE
    fill(&p, 9);
    q = p;
    memset(&p.ble_dev, 0xA5, sizeof p.ble_dev);
    memset(&p.fav, 0xA5, sizeof p.fav);
    r = persist_upgrade(&p, (int)offsetof(persist_v3_t, ble_dev));
    check("a BLE build's record from before the device store: whole, address, trims and bond kept, no device, no favorites",
          r == (int)sizeof p && !memcmp(p.ble_addr, q.ble_addr, sizeof p.ble_addr) && !memcmp(p.ble_bond, q.ble_bond, sizeof p.ble_bond) &&
          !memcmp(p.ble_rf, q.ble_rf, sizeof p.ble_rf) && p.bp23 == q.bp23 && !memcmp(&p.fav, &(fav_t){0}, sizeof p.fav));
    fill(&p, 9);
    q = p;
    memset(&p.fav, 0xA5, sizeof p.fav);
    r = persist_upgrade(&p, (int)offsetof(persist_v3_t, ble_addr));
    check("a record from a build without BLE: whole, no address, no favorites, the settings word kept",
          r == (int)sizeof p && p.bp23 == q.bp23 && !memcmp(&p.fav, &(fav_t){0}, sizeof p.fav));
#endif
}

#if FELUCCA_USB_AUDIO && FELUCCA_USB_AUDIO_8
/* eight channels (USB_AUDIO_8): a four-channel build's record: its untouched routing is this build's default, a chosen
 * one stays as it was; saved under its own mark, so a four-channel build reads its default */
static void t_ua(void)
{
    persist_t c;
    memset(&c, 0, sizeof c);
    c.ua_mark3 = PERSIST_UA_MARK3;
    c.ua_dst[UAS_T1] = UAD_1, c.ua_dst[UAS_T2] = UAD_2, c.ua_dst[UAS_T3] = UAD_3, c.ua_dst[UAS_DRUMS] = UAD_4;
    persist_ua_load(&c);
    check("USB AUDIO 8: four channels' default routing read: this build's (T1 1+2, T2 3+4, T3 5+6, DRUM BUS 7+8)",
          ua_dst[UAS_T1] == UAD_12 && ua_dst[UAS_T2] == UAD_34 && ua_dst[UAS_T3] == UAD_56 && ua_dst[UAS_DBUS] == UAD_78 && !ua_dst[UAS_DRUMS]);
    c.ua_mark3 = 0, c.ua_mark = PERSIST_UA_MARK;                 /* (.. and one of before 2026-10-17: T1 T2 T3 DRUMS) */
    c.ua_src[0] = 4, c.ua_src[1] = 5, c.ua_src[2] = 6, c.ua_src[3] = 7;
    persist_ua_load(&c);
    check("USB AUDIO 8: an older record's default routing: this build's too", ua_dst[UAS_T1] == UAD_12 && ua_dst[UAS_DBUS] == UAD_78 && !ua_dst[UAS_DRUMS]);
    c.ua_mark = 0, c.ua_mark3 = PERSIST_UA_MARK3;
    c.ua_dst[UAS_T2] = UAD_NONE;
    persist_ua_load(&c);
    check("USB AUDIO 8: a chosen four-channel routing stays", ua_dst[UAS_T1] == UAD_1 && !ua_dst[UAS_T2] && ua_dst[UAS_DRUMS] == UAD_4 && !ua_dst[UAS_DBUS]);
    ua_dst[UAS_RA] = UAD_78, ua_dst[UAS_T1] = UAD_6;
    persist_ua_save(&c);
    ua_route_default();
    persist_ua_load(&c);
    check("USB AUDIO 8: saved under its own mark (no four-channel build's) and read back", c.ua_mark3 == PERSIST_UA_MARK8 &&
          c.ua_mark3 != PERSIST_UA_MARK3 && !c.ua_mark && ua_dst[UAS_RA] == UAD_78 && ua_dst[UAS_T1] == UAD_6);
    ua_route_default();
}
#elif FELUCCA_USB_AUDIO
/* the USB routing (SYSTEM > USB AUDIO), appended last: an older record reads whole with the defaults, a UAR1 record's
 * -3 / -6 dB sums load as L+R (the user, 2026-10-15: one sum, (L + R) / 2) */
static void t_ua(void)
{
    persist_v3_t p, q;
    persist_t c;                                   /* (the record converted to PER4: what the build then reads) */
    int r;
    fill(&p, 7);
    q = p;
    memset(p.ua_src, 0xA5, sizeof p.ua_src), p.ua_mark = 0xA5A5A5A5u;
    memset(p.ua_dst, 0xA5, sizeof p.ua_dst), p.ua_mark3 = 0xA5A5A5A5u;
    r = persist_upgrade(&p, (int)offsetof(persist_v3_t, ua_src));
    persist_from_v3(&c, &p), persist_ua_load(&c);
    check("USB AUDIO: a record from before it reads whole, the routing the default, the favorites kept",
          r == (int)sizeof p && ua_ident && !memcmp(&p.fav, &q.fav, sizeof p.fav) && p.bp23 == q.bp23);
    /* a UAR2 record (each channel's source, 2026-10-15/16): read whole, converted to each source's channels */
    fill(&p, 7);
    p.ua_mark = PERSIST_UA_MARK;
    p.ua_src[0] = 1, p.ua_src[1] = 2, p.ua_src[2] = 11 + 9, p.ua_src[3] = 7;   /* (MAIN L, MAIN R, DR10, DRUMS) */
    memset(p.ua_dst, 0xA5, sizeof p.ua_dst), p.ua_mark3 = 0xA5A5A5A5u;
    r = persist_upgrade(&p, (int)offsetof(persist_v3_t, ua_dst));
    persist_from_v3(&c, &p), persist_ua_load(&c);
    check("USB AUDIO: a UAR2 record reads whole: MAIN L + R on 1, 2 -> MASTER on 1+2, DR10 on 3, DRUMS on 4, T1..T3 none",
          r == (int)sizeof p && ua_dst[UAS_MAIN] == UAD_12 && ua_dst[UAS_RA - 1u] == UAD_3 && ua_dst[UAS_DRUMS] == UAD_4 &&
          ua_dst[UAS_T1] == UAD_NONE && ua_dst[UAS_T3] == UAD_NONE && dlt_mask == 1u << (DRUM_LANES - 1u));
    p.ua_mark = PERSIST_UA_MARK1;
    p.ua_src[0] = 4, p.ua_src[1] = 11, p.ua_src[2] = 13 + 9, p.ua_src[3] = 13 + 10;   /* (M-6, B-3, DR10, out of range: 10 lanes) */
    persist_from_v3(&c, &p), persist_ua_load(&c);
    check("USB AUDIO: a UAR1 record: the -6 dB master on 1 (its sum), the bus on 2, a lane kept, out of range none",
          ua_dst[UAS_MAIN] == UAD_1 && ua_dst[UAS_DBUS] == UAD_2 && ua_dst[UAS_RA - 1u] == UAD_3 && ua_dst[UAS_DRUMS] == UAD_NONE);
    persist_ua_save(&c);
    ua_route_default();
    persist_ua_load(&c);
    check("USB AUDIO: saved as UAR3 (UAR2's mark cleared) and read back", c.ua_mark3 == PERSIST_UA_MARK3 && !c.ua_mark &&
          ua_dst[UAS_MAIN] == UAD_1 && ua_dst[UAS_RA - 1u] == UAD_3 && !ua_ident);
    /* a UAR3 record of before RET A B C (2026-10-29: 16 sources, the record's other bytes 0, as persist_ua_save writes
     * them): read as it was, the returns NONE; one of today's keeps them */
    memset(c.ua_dst, 0, sizeof c.ua_dst);
    c.ua_dst[UAS_MAIN] = UAD_12, c.ua_dst[UAS_T1] = UAD_3, c.ua_dst[UAS_DR1 + 9] = UAD_4, c.ua_mark3 = PERSIST_UA_MARK3;
    ua_dst[UAS_RA] = ua_dst[UAS_RA + 2] = UAD_34;
    persist_ua_load(&c);
    check("USB AUDIO: a UAR3 record of 16 sources: as saved, RET A B C NONE (no return tapped)",
          ua_dst[UAS_MAIN] == UAD_12 && ua_dst[UAS_T1] == UAD_3 && ua_dst[UAS_RA - 1u] == UAD_4 && ua_dst[UAS_RA] == UAD_NONE &&
          ua_dst[UAS_RA + 1] == UAD_NONE && ua_dst[UAS_RA + 2] == UAD_NONE && !ua_ret_on);
    ua_dst[UAS_RA + 1] = UAD_12;
    ua_route_apply();
    persist_ua_save(&c);
    ua_route_default();
    persist_ua_load(&c);
    check("USB AUDIO: RET B on 1+2 saved and read back", c.ua_dst[UAS_RA + 1] == UAD_12 && ua_dst[UAS_RA + 1] == UAD_12 &&
          ua_ret_on == 2u && ua_dst[UAS_MAIN] == UAD_12);
    ua_route_default();
}
#endif

/* PER4 (2026-10-20): one layout whatever the build's switches; this file is built plain, with USB audio and with BLE
 * (run_tests.sh), and each build checks the same numbers */
#define PERSIST4_EXPECT ((16u + sizeof(panel_t) + sizeof(arr_rec_t) + 12u + 8u + 100u + 28u + 70u + 136u + 4u + 2u + 4u + 24u + 4u + 64u + 4u + 4u + PERSIST4_BT_KEPT + PERSIST4_BLE_KEPT + PERSIST4_WIFI_NETS + 6u + 3u) & ~3u)   /* (+ ext_ver, CLK OUT's and LINK's modes, LINK OFS, 6 B, 2026-10-29; + the saved Wi-Fi networks and MODE AP's network, 336 B; + open_proj and its 3 spare, f6b622a1; + clk_ofs 95609113; + the kept BT audio and BT MIDI devices 1f3bf139 / 7e89ec48, the whole rounded to 4) */
static void t_layout(void)
{
    char w[160];
    snprintf(w, sizeof w, "PER4: the same size in every build (the switches move nothing): %u B (expected %u; panel %u, song %u)",
             (unsigned)sizeof(persist_t), (unsigned)PERSIST4_EXPECT, (unsigned)sizeof(panel_t), (unsigned)sizeof(arr_rec_t));
    check(w, sizeof(persist_t) == PERSIST4_EXPECT);
    printf("  offsets: bp23 %u ble %u fav %u ua_src %u ua_mark %u ua_dst %u ua_mark3 %u bt_rec %u bt_key %u\n",
           (unsigned)offsetof(persist_t, bp23), (unsigned)offsetof(persist_t, ble_addr), (unsigned)offsetof(persist_t, fav),
           (unsigned)offsetof(persist_t, ua_src), (unsigned)offsetof(persist_t, ua_mark), (unsigned)offsetof(persist_t, ua_dst),
           (unsigned)offsetof(persist_t, ua_mark3), (unsigned)offsetof(persist_t, bt_rec), (unsigned)offsetof(persist_t, bt_key));
    check("... every field at its place: settings word, BLE, favorites, USB routing, Bluetooth",
          offsetof(persist_t, bp23) == 16u + sizeof(panel_t) + sizeof(arr_rec_t) + 8u &&
          offsetof(persist_t, fav) == offsetof(persist_t, ble_addr) + 206u &&
          offsetof(persist_t, ua_src) == offsetof(persist_t, fav) + 136u &&
          offsetof(persist_t, bt_rec) == offsetof(persist_t, ua_mark3) + 4u && offsetof(persist_t, bt_key) + 32u == offsetof(persist_t, open_proj) &&
          offsetof(persist_t, open_proj) + 4u == offsetof(persist_t, clk_ofs) && offsetof(persist_t, clk_ofs) + 4u == offsetof(persist_t, bt_kept) &&
          offsetof(persist_t, bt_kept) + PERSIST4_BT_KEPT == offsetof(persist_t, ble_kept) &&
          offsetof(persist_t, ble_kept) + PERSIST4_BLE_KEPT == offsetof(persist_t, wifi_nets) &&
          offsetof(persist_t, wifi_nets) + PERSIST4_WIFI_NETS == offsetof(persist_t, ext_ver) &&      /* (the ext bytes after the Wi-Fi networks: 92c3eb86) */
          offsetof(persist_t, ext_ver) + 4u == offsetof(persist_t, link_ofs) &&
          sizeof(persist_t) - offsetof(persist_t, link_ofs) - sizeof(int16_t) < 4u &&
          PERSIST4_LEN0 == (int)offsetof(persist_t, open_proj));
    check("... and it fits a sector and stays below SLOOP 2.5's", sizeof(persist_t) <= ST_PAYLOAD_MAX && sizeof(persist_t) < 88u + 1464u);
}

/* VU FLOOR is gone (core/vufloor.h: fixed -40 dBFS since 2026-10-31): rsv_pj[0] stays in the record, ignored; a record from before has 0 there */
static void t_vufloor(void)
{
    persist_t p;
    persist_v3_t old;
    fill(&old, 21);
    persist_from_v3(&p, &old);
    check("VU FLOOR retired: a record converted from an older layout has 0 in its (ignored) byte", p.rsv_pj[0] == 0u);
}

static void t_flash(void)
{
    persist_t p, q, r;
    persist_v3_t old;
    int n;
    uint32_t i;
    memset(nor, 0xFF, sizeof nor);
    memset(&fav, 0, sizeof fav);
    fav_set(2, "SOUL ORGAN", 1), fav_user_set(0, 1);
    fill(&old, 21);
    persist_from_v3(&p, &old);
    persist_fav_save(&p);
    check("saved (st_save of the settings object)", st_save(OBJ_SETTINGS, &p, sizeof p) == 0);
    memset(&q, 0xCC, sizeof q);
    n = st_load(OBJ_SETTINGS, &q, sizeof q);
    check("read back whole, byte for byte", n == (int)sizeof q && !memcmp(&p, &q, sizeof p));
    memset(&fav, 0, sizeof fav);
    persist_fav_load(&q);
    check("... and its favorites come back, the record PER4, the settings word kept", q.magic == PERSIST_MAGIC4 &&
          q.bp23 == old.bp23 && fav_has(2, "SOUL ORGAN") && fav_user_has(0) && fav_count() == 1u);
    /* another build's fields (here: bytes this build has no use for) survive a save that starts from the record read */
    r = q;
    memset(r.bt_key, 0x5A, sizeof r.bt_key), memset(r.ua_dst, 0x3C, sizeof r.ua_dst);
    p = r;                                         /* (settings_save: p = persist_saved, then this build's own fields) */
    persist_fav_save(&p);
    check("a save keeps the fields of another build's switches as read (settings_save starts from the record read)",
          !memcmp(p.bt_key, r.bt_key, sizeof p.bt_key) && !memcmp(p.ua_dst, r.ua_dst, sizeof p.ua_dst));
    for (i = 0; i < 0x100000u; i++)
        if (nor[i] != 0xFF && (i < 0xFC000u || i >= 0xFE000u)) {
            check("nothing is written outside the settings object's two sectors", 0);
            return;
        }
    check("nothing is written outside the settings object's two sectors", 1);
}

/* SEL CH (bp_set.c BPS_SELCH, issue 265) in the settings record's rsv_pj[0] (VU FLOOR's retired byte): 0x80 | the value;
 * a byte without bit 7 (0, or VU FLOOR's 0..7 of 2026-10-28..31) reads the default 4; OFF, 1..16, ANY read back as saved */
static void t_selch(void)
{
#if FELUCCA_MIDI_CH
    static const int16_t V[] = {0, 1, 4, 16, SELCH_ANY};
    unsigned i;
    int ok = 1;
    for (i = 0; i < 8u; i++) {                      /* (VU FLOOR's old bytes, and 0) */
        bp_set[BPS_SELCH] = 9;
        selch_from_rec(i);
        ok &= bp_set[BPS_SELCH] == SELCH_DEF;
    }
    for (i = 0; i < sizeof V / sizeof V[0]; i++) {
        uint8_t b;
        bp_set[BPS_SELCH] = V[i];
        b = selch_to_rec();
        bp_set[BPS_SELCH] = 9;
        selch_from_rec(b);
        ok &= (b & 0x80u) && bp_set[BPS_SELCH] == V[i];
    }
    selch_from_rec(0x80u | 99u);                    /* (out of range: the default) */
    ok &= bp_set[BPS_SELCH] == SELCH_DEF;
    check("settings record: SEL CH OFF / 1..16 / ANY read back; VU FLOOR's old byte, 0 or out of range: 4", ok);
#endif
}

/* CLK OUT's mode, LINK, LINK OFS and CLK IN = LINK beside the settings word (project.c persist_ext_*; 2026-10-29): a record from before has ext_ver 0 and
 * reads CLK OUT BOTH (USB without BLE), LINK ON+S/S, LINK OFS = CLK OFS; a newer one reads what was saved */
static void t_syncext(void)
{
    persist_t r;
    int ok = 1;
    memset(&r, 0, sizeof r);
    r.clk_ofs[0] = 17;
#if FELUCCA_MIDI_CLKOUT
    clko_on = CLKO_BOTH;                            /* (the word's bit 26 of a record from before) */
    persist_ext_load(&r);
#if FELUCCA_BLE
    ok &= clko_on == CLKO_BOTH;
#else
    ok &= clko_on == CLKO_USB;
#endif
#endif
#if FELUCCA_LINK
    link_mode = LINK_OFF;
    song.g[G_SYNC] = SYNC_AUTO;
    persist_ext_load(&r);
    ok &= link_mode == LINK_ONSS && song.g[G_SYNC] == SYNC_AUTO;   /* (before the setting: Link shared play / stop) */
#endif
#if FELUCCA_MIDI_CLOCK
    sync_ofs[2] = 0;
    persist_ofs_load(&r);
    ok &= sync_ofs[2] == 17;                        /* (Link used CLK OFS) */
    r.ext_ver = 1;
    r.link_ofs = -42;
    persist_ofs_load(&r);
    ok &= sync_ofs[2] == -42 && sync_ofs[0] == 17;  /* (LINK OFS its own; CLK OFS stays the record's clk_ofs[0], 95609113) */
    sync_ofs[0] = sync_ofs[2] = 0;
#endif
    check("settings record ext: an older record reads CLK OUT BOTH, LINK ON+S/S, LINK OFS = CLK OFS; a newer one its own LINK OFS", ok);
#if FELUCCA_MIDI_CLKOUT && FELUCCA_BLE
    {
        static const uint8_t M[] = {CLKO_USB, CLKO_BLE, CLKO_BOTH};
        unsigned i;
        ok = 1;
        for (i = 0; i < sizeof M; i++) {
            persist_t q;
            memset(&q, 0, sizeof q);
            clko_on = M[i];
            persist_ext_save(&q);
            clko_on = CLKO_BOTH;                    /* (the word brings ON back; the record says which) */
            persist_ext_load(&q);
            ok &= clko_on == M[i];
        }
        check("settings record ext: CLK OUT USB / BLE / BOTH each read back as saved", ok);
    }
#endif
#if FELUCCA_LINK
    {
        unsigned i;
        ok = 1;
        for (i = 0; i <= LINK_ONSS; i++) {
            persist_t q;
            memset(&q, 0, sizeof q);
            link_mode = (uint8_t)i;
            song.g[G_SYNC] = SYNC_LINK;
            persist_ext_save(&q);
            link_mode = LINK_ONSS;
            song.g[G_SYNC] = SYNC_AUTO;             /* (the word read AUTO for a LINK) */
            persist_ext_load(&q);
            ok &= link_mode == i && song.g[G_SYNC] == SYNC_LINK;
        }
        song.g[G_SYNC] = SYNC_BLE;
        ok &= (song.g[G_SYNC] == SYNC_BLE);
        check("settings record ext: LINK OFF / ON / ON+S/S and CLK IN LINK each read back as saved", ok);
        link_mode = LINK_ONSS;
        song.g[G_SYNC] = SYNC_AUTO;
    }
#endif
    clko_on = 0;
}

int main(void)
{
    t_store();
    t_layout();
    t_record();
    t_vufloor();
    t_syncext();
    t_selch();
#if FELUCCA_USB_AUDIO
    t_ua();
#endif
    t_flash();
    printf("favorites: %s\n", bad ? "FAILED" : "all ok");
    return bad;
}
