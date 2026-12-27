/* SPDX-License-Identifier: GPL-3.0-only */
/* The project kept and put back by a computer (FELUCCA_PROJ_PC, firmware/src/io/editor/ed_openprj.c), in tests/project_scope_test.c's
 * place (-DOPENPRJ -DFELUCCA_PROJ_PC=1): the file OPENPRJ driven through ed_comp.c's hooks as fm1-base's companion drives them.
 *   - a snapshot writes nothing; read again after its recall it is the same, byte for byte (the work, its edits not saved,
 *     the scenes, the patterns, the song, the BARS);
 *   - a recall changes no record of any slot; a restart opens it again; SAVE puts it into a slot, a LOAD drops it;
 *   - cut at every flash write, refused for want of room, damaged: the slots whole, and the next recall goes in */
static uint32_t flushed;
static void ui_say(const char *a, const char *b) { (void)b; str_cpy(last_msg, a, sizeof last_msg); }
#define BK_FLUSH() (flushed++)
#include "../firmware/src/drums/drum_kits.c"
#include "../firmware/src/io/editor/ed_out.h"
static uint8_t ed_out[ED_PAYLOAD_N + 1u];
static uint32_t ed_n;
static void ed_b(uint32_t v) { if (ed_n < sizeof ed_out - 1u) ed_out[ed_n++] = (uint8_t)(v & 0x7Fu); }
static void ed_str(const char *s, uint32_t max) { uint32_t i; for (i = 0; s && s[i] && i < max; i++) ed_b((uint8_t)s[i]); ed_b(0); }
static void ed_begin(uint32_t c) { (void)c; ed_n = 5; }
static uint32_t ed_unpack7(const uint8_t *a, uint32_t na, uint8_t *out, uint32_t max) { (void)a, (void)na, (void)out, (void)max; return 0; }
#include "../firmware/src/io/editor/ed_drums.c"
/* the user sample slots' doubles (none here) */
static uint8_t ed_smp_open[3];
static int ed_smp_erase(uint32_t k, int all) { (void)k, (void)all; return -1; }
static uint32_t ed_smp_slot(uint32_t k) { (void)k; return 0; }
static void ed_smp_inval(uint32_t k) { (void)k; }
static int st_blank;
static int fl_write(uint32_t o, const void *s, uint32_t n) { (void)o, (void)s, (void)n; return -1; }
static int fl_erase4k_quiet(uint32_t o, uint32_t *t) { (void)o, (void)t; return -1; }
static uint32_t recalls;
static void prj_recalled(void) { recalls++; settings_save(); }
#define FELUCCA_ED_COMPANION 1
#include "../firmware/src/io/editor/ed_backup.c"

static uint32_t of_size(uint32_t *flags)
{
    char nm[8];
    uint32_t k, f, s, r;
    if (ed_cp_file(ED_CP_OPJ, nm, &k, &f, &s, &r) || strcmp(nm, "OPENPRJ"))
        return 0;
    if (flags)
        *flags = f;
    return s;
}
static uint8_t A[65536], B[65536];
static uint32_t snap_read(uint8_t *b, uint32_t chunk)  /* as CF_READ: the size asked before each chunk */
{
    uint32_t n = of_size(0), o, k;
    for (o = 0; o < n; o += k) {
        k = n - o < chunk ? n - o : chunk;
        if (of_size(0) != n || ed_cp_read(ED_CP_OPJ, o, b + o, k))
            return 0;
    }
    return n;
}
static int recall(const uint8_t *b, uint32_t n)        /* 0 done, -1 refused (as CP_FLASH), -2 busy */
{
    uint32_t o, k, f;
    if (ed_cp_begin(ED_CP_OPJ, n))
        return -1;
    for (o = 0; o < n; o += k) {
        k = n - o < 500u ? n - o : 500u;
        (void)of_size(&f);
        if (!(f & 8u) && ed_cp_busy())
            return -2;
        if (ed_cp_write(ED_CP_OPJ, o, b + o, k))
            return -1;
    }
    return ed_cp_commit(ED_CP_OPJ);
}
static psnap_t p0, p1;
static int slots_whole(void)                           /* projects 1 and 2: every saved record byte for byte */
{
    uint32_t was = slg.proj;
    int ok;
    ok = !slg_open_proj(0) && as_snap(&p0, 0);
    ok &= !slg_open_proj(1) && as_snap(&p1, 0);
    (void)slg_open_proj(was);
    return ok;
}
static void slots_note(void)
{
    uint32_t was = slg.proj;
    (void)slg_open_proj(0), snapshot_to(&p0);
    (void)slg_open_proj(1), snapshot_to(&p1);
    (void)slg_open_proj(was);
}
static uint8_t img[sizeof nor];
static uint32_t rnd = 7;
static uint32_t rn(void) { return rnd = rnd * 1664525u + 1013904223u; }
/* every record of project p, saved, autosave's and live (without the stamps: sequence numbers): a CRC; lv: how many are live */
static uint32_t slot_sum(uint32_t p, uint32_t *lv)
{
    uint32_t was = slg.proj, i, c = 0xFFFFFFFFu, h[2];
    *lv = 0;
    (void)slg_open_proj(p);
    for (i = 0; i < SLG_IX; i++) {
        int n = SLG_KNOWN(i) && !SLG_DEV(i) && slg_has(i) ? slg_get(i, sec_rbuf) : 0;
        uint32_t o = i >= SLG_LV0 ? 4u : 0u;
        if (n <= (int)o)
            continue;
        *lv += o != 0;
        h[0] = i, h[1] = (uint32_t)n;
        c = st_crc_upd(st_crc_upd(c, h, sizeof h), sec_rbuf + o, (uint32_t)n - o);
    }
    (void)slg_open_proj(was);
    return c;
}
/* project 1 left by a recall and by a LOAD of project 2: the same records in it (saved: 1 once SAVEd, 0 never; again: opened
 * again as LOAD opens it, a blank work when it has no state) */
static int leaves_same(const uint8_t *b, uint32_t n, int saved, int again)
{
    uint32_t w, c[2], lv[2], l0 = 0;
    int ok = 1;
    static uint8_t im[sizeof nor];
    memcpy(im, nor, sizeof nor);
    for (w = 0; w < 2u; w++) {
        memcpy(nor, im, sizeof nor);
        open_proj = 0;
        restart();
        ok &= project_clear(0) == 0;
        make(4);
        ok &= pat_store_slot(0, 0) == 0 && pat_store_slot(1, 0) == 0;
        pat_cur[0] = pat_cur[1] = 0;
        if (saved)
            ok &= project_save_all(0) == 0;
        make(5);
        pat_cur[0] = pat_cur[1] = 0;
        if (again) {
            ok &= project_open(1) >= 0;
            (void)slot_sum(0, &l0);
            if (!project_open(0))
                make(9);                               /* (another work in the same slots) */
        }
        ok &= w ? !recall(b, n) : project_open(1) >= 0;
        sections_write();
        c[w] = slot_sum(0, &lv[w]);
    }
    printf("project 1 %s%s: live %u; left by a LOAD %08X (%u live), by a recall %08X (%u live)\n", saved ? "saved" : "never saved",
           again ? ", opened again" : "", l0, c[0], lv[0], c[1], lv[1]);
    memcpy(nor, im, sizeof nor);
    open_proj = 0;
    restart();
    return ok && c[0] == c[1] && lv[0] == lv[1];
}
static void t_openprj(void)
{
    uint32_t n, m, i, f, all, done, old = 0, neu = 0;
    int rc;
#if FELUCCA_AUTO
    (void)auto_for(&proj_tmp.cur, 1); (void)auto_for(&sec_stage_p, 1); (void)auto_for(&got, 1); auto_init();
#endif
    fresh();
    make(3), project_save(0);
    check("project 2: a scene and its state", open_p(1) && (make(2), project_save(1), state_save()) == 0);
    (void)open_p(0);
    make(1), project_save(0);
    make(2), project_save(2);
    (void)state_save();
    make(4), (void)pat_leave_all();                    /* (edits of patterns, not saved) */
    make(5), take(5);                                  /* (and the work's own) */
    scene_bars[2] = 7;
    arrangement.count = 2, arrangement.entry[0].scene = 0, arrangement.entry[1].scene = 2, arrangement.entry[0].bars = 3;
    sections_write();
    slots_note();
    memcpy(img, nor, sizeof nor);
    n = snap_read(A, 256);
    printf("the snapshot: %u bytes; %u live patterns; work %u bytes\n", n, pat_live_count(), opj_gl[0]);
    check("a snapshot: read, the flash as it was", n > 500u && !memcmp(img, nor, sizeof nor));
    check("... in chunks of 61 bytes: the same", snap_read(B, 61) == n && !memcmp(A, B, n));
    song.playing = 1;
    check("... while playing: the same", snap_read(B, 256) == n && !memcmp(A, B, n));
    sec_dirty = 1;
    check("... a record waiting for flash: not now (0)", !of_size(0));
    sec_dirty = 0, song.playing = 0;

    make(9), scene_bars[2] = 0, arrangement.count = 0;
    rc = recall(A, n);
    check("the recall: done, in no slot", !rc && open_proj == PROJ_HID && slg.proj == PROJ_HID && recalls == 1u && !project_slot_used(PROJ_HID));
    check("... the work, the song and the BARS as they were", (proj_capture(&got, &gotd), sec_canon(&got), same_as(&got, 5)) &&
          scene_bars[2] == 7u && arrangement.count == 2u && arrangement.entry[0].bars == 3u);
    m = snap_read(B, 256);
    check("... a snapshot of it: the same, byte for byte", m == n && !memcmp(A, B, n));
    check("... projects 1 and 2: every saved record as it was", slots_whole());
    restart();
    check("... after a restart: open, its records there", open_proj == PROJ_HID && slg_has(SEC_ID_STATE) && pat_live_count() && slots_whole());
    check("... again, over itself", !recall(A, n) && snap_read(B, 256) == n && !memcmp(A, B, n) && slots_whole());

    song.playing = 1;
    rc = recall(A, n);
    check("playing: BEGIN asks for the stop, the DATA waits", rc == -2 && transport_req == 2u && !proj_rx);
    song.playing = 0, transport_req = 0;
    (void)of_size(&f);
    check("... stopped: it goes in", !(f & 8u) && !recall(A, n) && slots_whole());

    /* ---- out of the hidden project */
    memcpy(img, nor, sizeof nor);
    rc = project_save_all(1);
    if (!rc)
        proj_hid_drop();
    slots_note();                                      /* (project 2 is the recall now) */
    check("SAVE into project 2: it holds the recall, the hidden one empty", !rc && open_proj == 1u && !slg_hid &&
          (proj_capture(&got, &gotd), sec_canon(&got), same_as(&got, 5)) && slg_has(SEC_ID_STATE) && slg_has(PAT_ID(0, 0)));
    restart();
    check("... after a restart too, the hidden project empty", open_proj == 1u && !slg_hid && slots_whole());
    memcpy(nor, img, sizeof nor);
    open_proj = PROJ_HID;
    restart();
    rc = project_open(0);
    proj_hid_drop();
    restart();
    check("LOAD of project 1: the recall gone, its room back", rc == 1 && open_proj == 0u && !slg_hid);
    slots_note();
    make(7);

    /* ---- a power cut at every write of a recall, a project of a slot open; then with a recall open */
    for (i = 0; i < 2u; i++) {
        uint32_t c;
        if (i)
            (void)recall(A, n);
        else
            (void)pat_leave_all();
        sections_write();
        memcpy(img, nor, sizeof nor);
        for (c = 1, all = 1, done = 0, old = neu = 0; !done && c < 5000u; c++) {
            memcpy(nor, img, sizeof nor);
            open_proj = i ? PROJ_HID : 0u;
            restart();
            make(7);
            cut_in = (int)c;
            rc = recall(A, n);
            done = cut_in > 0;
            cut_in = -1;
            all &= (rc == 0) == (open_proj == PROJ_HID) || i;
            neu += rc == 0, old += rc != 0;
            restart();
            all &= (uint32_t)slots_whole();
            all &= (uint32_t)(!recall(A, n) && snap_read(B, 256) == n && !memcmp(A, B, n) && slots_whole());
        }
        printf("cut at each of %u writes: %u not done, %u done\n", c - 1u, old, neu);
        check(i ? "... a recall open: the slots whole each time, the next recall goes in" :
                  "a recall cut at every write: project 1 open and whole, the next recall goes in", all && done && old);
    }

    /* ---- damaged streams (their CRC would stop them: the platform's); never past a buffer, the slots whole */
    memcpy(img, nor, sizeof nor);
    for (i = 0, all = 1; i < 3000u; i++) {
        uint32_t k;
        if (i % 50u == 0u) {
            memcpy(nor, img, sizeof nor);
            open_proj = 0;
            restart();
        }
        memcpy(B, A, n);
        for (k = 0; k < 1u + i % 4u; k++)
            B[rn() / 7u % (i % 3u ? n : 40u)] = (uint8_t)(rn() >> 13);
        (void)recall(B, i % 5u ? n : 1u + rn() / 3u % n);
        opj_poll();
        all &= !proj_rx && !proj_tmp_lent && slg.proj == open_proj && (i % 25u || slots_whole());
    }
    check("3000 damaged recalls: nothing held after, the slots whole", all);
    memcpy(nor, img, sizeof nor);
    open_proj = 0;
    restart();
    rc = ed_cp_begin(ED_CP_OPJ, n) || ed_cp_write(ED_CP_OPJ, 0, A, 500);
    f = proj_rx;
    fm1_ms += 10001u;
    opj_poll();
    check("a recall left half sent: given up after 10 s, project 1 open", !rc && f && !proj_rx && !proj_tmp_lent && slg.proj == 0u && slots_whole());

    /* ---- what a recall leaves in the project that was open: what a LOAD leaves */
    (void)project_open(0);
    for (i = 0, all = 1; i < 4u; i++)
        all &= leaves_same(A, n, (int)(i & 1u), (int)(i >> 1));
    check("a recall leaves the open project's records as a LOAD leaves them, live patterns too", all);

    /* ---- something else between two frames of a recall: a file listed, a pattern or a scene stored, a LOAD, a SAVE, DELETE */
    for (i = 0; i < 2u; i++) {                         /* (a project of a slot open; a recall open) */
        uint32_t w, at, saved = 0;
        if (i)
            (void)recall(A, n);
        sections_write();
        memcpy(img, nor, sizeof nor);
        for (w = 0, all = 1; w < 8u; w++)
            for (at = 1; at < n; at += 37u) {
                char nm[8];
                uint32_t k, sz, r, o, q;
                memcpy(nor, img, sizeof nor);
                open_proj = i ? PROJ_HID : 0u;
                restart();
                make(8);
                rc = ed_cp_begin(ED_CP_OPJ, n) || ed_cp_write(ED_CP_OPJ, 0, A, at);
                all &= slg.proj == open_proj;
                switch (w) {
                case 0:
                    for (q = 0; q < BK_N; q++)
                        (void)ed_cp_file(q, nm, &k, &f, &sz, &r);
                    break;
                case 1: (void)pat_store_slot(0, 7), slots_note(); break;
                case 2: project_save(5), slots_note(); break;
                case 3: (void)project_open(1), proj_hid_drop(); break;
                case 4: saved = !project_save_all(0); proj_hid_drop(); slots_note(); break;
                case 5: (void)project_clear(1), slots_note(); break;
                case 6: fm1_ms += 10001u, opj_poll(); break;
                default: (void)sec_capture();
                }
                o = open_proj;
                rc = rc || ed_cp_write(ED_CP_OPJ, at, A + at, n - at) || ed_cp_commit(ED_CP_OPJ);
                opj_poll();
                all &= w && !(w == 7u && !rc) ? rc && open_proj == o : !rc && open_proj == PROJ_HID && snap_read(B, 256) == n && !memcmp(A, B, n);
                all &= !proj_rx && !proj_tmp_lent && bk.obj < 0 && slg.proj == open_proj && slots_whole();
                if (w == 4u)                           /* (what the SAVE stored is the work of then, never the recall) */
                    all &= saved && (proj_capture(&got, &gotd), sec_canon(&got), take(8), !same_as(&got, 5));
                all &= !recall(A, n) && snap_read(B, 256) == n && !memcmp(A, B, n);
                if (w == 1u || w == 2u || w == 4u || w == 5u) {   /* (the slots as img has them, for the next) */
                    memcpy(nor, img, sizeof nor);
                    open_proj = i ? PROJ_HID : 0u;
                    restart();
                    slots_note();
                }
                if (!all) {
                    printf("open %u, case %u, at %u\n", i, w, at);
                    at = n, w = 8;
                }
            }
        check(i ? "... a recall open: the same" :
                  "8 things done between two frames of a recall: listing changes nothing, the others end it; no slot gets its bytes", all);
        memcpy(nor, img, sizeof nor);
        open_proj = i ? PROJ_HID : 0u;
        restart();
    }
    /* BEGIN alone, then nothing: snapshots again after 10 s */
    rc = ed_cp_begin(ED_CP_OPJ, n);
    f = of_size(0);
    fm1_ms += 10001u, opj_poll();
    check("BEGIN and no DATA: given up after 10 s", !rc && !f && of_size(0));

    /* ---- over and over (compactions), then no room */
    for (i = 0, all = 1, erases = 0; i < 80u; i++) {
        all &= !recall(A, n);
        if (i % 9u == 0u)
            restart();
        if (i % 13u == 0u)
            all &= project_open(0) == 1, proj_hid_drop();
    }
    printf("80 recalls: %u erases\n", erases);
    check("80 recalls, restarts and loads between: the slots whole", all && erases && slots_whole());
    (void)project_open(0), proj_hid_drop();
    for (i = 3, rc = 0; i < SEC_IDS && !rc; i++) {      /* dense scenes until refused */
        uint32_t j, k;
        host_tracks_init();
        for (k = 0; k < NTRK; k++) {
            trk[k].p[P_SLEN] = NSTEP;
            for (j = 0; j < NSTEP; j++)
                memset(&trk[k].step[j], (int)(1u + (i * 7u + j + k) % 200u), sizeof trk[k].step[j]);
        }
        memset(pat_cur, PAT_NONE, NTRK);
        project_save(i);
        rc = strcmp(last_msg, "SAVED");
    }
    (void)project_open(0);
    for (i = 0; i < 64u && !slg_put(SLG_ID_MPAT0 + i, A, 200, 0); i++)   /* (and small records to the reserve) */
        ;
    make(6), take(6);
    (void)pat_leave_all();
    sections_write();
    slots_note();
    last_msg[0] = 0;
    rc = recall(A, n);
    printf("log full: rc %d, \"%s\", MEM %u %%, open %u, work %d, slots %d\n", rc, last_msg, slg_used_pct(), open_proj, (proj_capture(&got, &gotd), sec_canon(&got), same_as(&got, 6)), slots_whole());
    check("the log full: MEM FULL, project 1 still open, the work and the slots as they were", rc && !strncmp(last_msg, "MEM FULL", 8) &&
          open_proj == 0u && slg.proj == 0u && (proj_capture(&got, &gotd), sec_canon(&got), same_as(&got, 6)) && slots_whole());
}
