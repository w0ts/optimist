/* SPDX-License-Identifier: GPL-3.0-only */
/* Projects own their scenes, patterns and song (docs/PROJECTS-DESIGN.md; firmware/src/storage/sections/sections.c, the
 * log's format 2 in sec_log.c) on a simulated NOR:
 *   - a project's state (PROJECT SAVE / LOAD), scenes and patterns are its own: another project opened sees none of
 *     them, and every operation there (scenes stored and cleared, patterns stored, cleared, written, its state saved,
 *     the whole project cleared) leaves the first project's records byte for byte;
 *   - a scene stored while playing waits in the arena and reaches the log before another project opens;
 *   - the song chain and the scenes' BARS are the project's;
 *   - a restart opens the project the settings say, with its chain;
 *   - DELETE / NEW: every record of that project gone, the others whole;
 *   - MEM FULL counts every project; clearing one makes room for another;
 *   - SAVE into another slot is a save as: every record of the open project copied over what the target held, the
 *     work its state; a power cut at any write leaves the target its old self or the whole copy; MEM FULL writes nothing.
 * Run by tests/run_tests.sh. */
#define FELUCCA_ARRANGER 1
#define FELUCCA_FLASH 1
#define FELUCCA_PATTERNS 1
#ifndef FELUCCA_MOTION
#define FELUCCA_MOTION 1
#endif
#ifndef SEC_LOG_SECTORS
#define SEC_LOG_SECTORS 8u                             /* (a small log: compactions early) */
#endif   /* (-DSEC_LOG_SECTORS=7u: the fake SD mode's log, FELUCCA_LAYOUT 1) */
#define main hostsim_main
#include "hostsim.c"
#undef main
#define PROJ_HOST 1
static uint32_t trk_def_engine(uint32_t i) { static const uint8_t E[NPART] = {0, 1, 3}; return i < NPART ? E[i] : 0u; }
#include "../firmware/src/storage/project.c"
static uint8_t nor[0x100000];
static uint32_t erases;                                /* (counted: a compaction under way) */
static int cut_in = -1;                                /* a power cut: the cut_in-th erase / program from now is half done and
                                                        * every one after it fails (-1: none) */
static int cut_now(void) { return cut_in == 0 || (cut_in > 0 && --cut_in == 0); }
static int st_read(uint32_t off, void *dst, uint32_t n) { memcpy(dst, nor + off, n); return 0; }
static int st_erase(uint32_t off)
{
    int c = cut_in == 0 ? 2 : cut_now();
    erases++;
    memset(nor + off, 0xFF, c == 2 ? 0u : c ? 2048u : 4096u);
    return c ? -1 : 0;
}
static int st_prog(uint32_t off, const void *src, uint32_t n)
{
    uint32_t i;
    int c = cut_in == 0 ? 2 : cut_now();
    n = c == 2 ? 0u : c ? n / 2u : n;
    for (i = 0; i < n; i++)
        nor[off + i] &= ((const uint8_t *)src)[i];
    return c ? -1 : 0;
}
#include "../firmware/src/storage/storage.c"
static union {
    project_t cur;
    uint8_t v8[PROJ_V8_N];
    uint8_t rec[SEC_REC_N];
} proj_tmp;
#include "../firmware/src/storage/drum_store.c"
#if FELUCCA_MOTION
#include "../firmware/src/storage/motion_flash.c"
#endif

static struct { int force, redraw; } ui;   /* (redraw: sections.c since LCD_DIRTY went, 26c6b7ac) */
static uint8_t sync_reload;
static void song_backup(void) {}
static void song_restore(void) {}
static char last_msg[64];
static void ui_message(const char *m) { str_cpy(last_msg, m, sizeof last_msg); }
static uint8_t flash_ok = 1;
static uint16_t sec_dirty;
static uint8_t song_dirty, settings_saved;
static void settings_save(void) { settings_saved++; }
static void project_apply(const project_t *p, const dlrec_t *d) { proj_apply(p, d, 1); }
static void sections_write(void);
static void persist_flush_now(void) { sections_write(); }   /* (project.c's: the arena, the song, the autosave) */
#include "../firmware/src/storage/sections/sections.c"
#if FELUCCA_AUTO
#include "auto_view.h"              /* (auto_store_same) */
#endif

static int bad;
static void check(const char *what, int ok)
{
    printf("%-100s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

/* ---- the work as "seed" s: the tracks' steps and values, a track left empty when (s & 16) */
static void make(uint32_t s)
{
    uint32_t i, k;
    host_tracks_init();
    for (i = 0; i < NTRK; i++) {
        trk[i].p[P_SLEN] = (int16_t)(8 + 4 * (s % 8u) + i);
        trk[i].p[P_SDIV] = (int16_t)(s % 3u);
        trk[i].p[P_SSWING] = (int16_t)(10 * i);
        trk[i].p[P_SGATE] = (int16_t)(40 + s);
        if (i == 2u && (s & 16u))
            continue;
        for (k = 0; k < 8u; k++)
            if (i == TRK_DRUM)
                dstep_set(&trk[i].dstep[k], (k + s) % DRUM_LANES, LV_NORM, 0);
            else {
                trk[i].step[k].note[0] = (uint8_t)(40u + 3u * s + k + i);
                trk[i].step[k].n = 1;
                trk[i].step[k].time = ST_NOTE;
            }
    }
    trk[1].p[P_REV] = (int16_t)(10 * (s % 8u));
    memset(&dl, 0, sizeof dl);
#if FELUCCA_AUTO
    for (k = 0; k < NTRK; k++)
        auto_w.l[k].n = 0;
    auto_w.on = 0;
#endif
#if FELUCCA_MOTION
    for (k = 0; k < 6u; k++)
        motion_set_event(&trk[k / 3u], k, P_CHOR, (int32_t)(s * 5u + k));
    auto_w.on = 3;
#endif
}
static project_t want[32], got;
static dlrec_t wantd[32], gotd;
static void take(uint32_t s) { proj_capture(&want[s], &wantd[s]); }
static int same_as(const project_t *p, uint32_t s)    /* p reads as made(s) */
{
    project_t w = want[s];
    sec_canon(&w);
    return !memcmp(p, &w, sizeof w);
}
static int scene_is(uint32_t slot, uint32_t s)        /* scene slot of the open project reads as made(s) */
{
    return sec_read(slot, &got, &gotd) && same_as(&got, s);
}
static int state_is(uint32_t s)                       /* the open project's state record reads as made(s), and loads so */
{
    int n = slg_get(SEC_ID_STATE, sec_rbuf);
    if (n <= 0 || !sec_decode(sec_rbuf, (uint32_t)n, &got, &gotd) || !same_as(&got, s))
        return 0;
    host_tracks_init();
    if (state_load() != 1)
        return 0;
    proj_capture(&got, &gotd);
    sec_canon(&got);
    return same_as(&got, s);
}
static uint32_t npat(void)                            /* pattern records of the open project (the log and the arena) */
{
    uint32_t k, s, n = 0;
    for (k = 0; k < NTRK; k++)
        for (s = 0; s < PAT_N; s++)
            n += slg_has(PAT_ID(k, s)) || sec_pend_has(SEC_PEND_PAT + PAT_N * k + s);
    return n;
}
typedef struct { uint8_t r[SLG_IDS][SEC_REC_MAX]; uint32_t l[SLG_IDS]; } psnap_t;   /* a project's records, every id (len 0: none) */
static psnap_t snap, snap2;
static void snapshot_to(psnap_t *s)
{
    uint32_t i;
    for (i = 0; i < SLG_IDS; i++) {
        int n = slg_get(i, s->r[i]);
        s->l[i] = n > 0 ? (uint32_t)n : 0u;
    }
}
/* (139 on: the state's extras, FX and drum LFO records; 139 is SX_ID_STATE, built with the automation store only) */
static int is_state_id(uint32_t i) { return i == SEC_ID_STATE || i == SEC_ID_PSTATE || i >= 139u; }
/* the open project's records as s's (the device-wide ones aside; nostate: its state's and sources' too) */
static int as_snap(const psnap_t *s, int nostate)
{
    uint32_t i;
    for (i = 0; i < SLG_IDS; i++) {
        int n = slg_get(i, sec_rbuf);
        if (SLG_GLOBAL(i) || (nostate && is_state_id(i)))
            continue;
        if ((n > 0 ? (uint32_t)n : 0u) != s->l[i] || (n > 0 && memcmp(sec_rbuf, s->r[i], (uint32_t)n)))
            return 0;
    }
    return 1;
}
static void snapshot(void) { snapshot_to(&snap); }
static int as_snapshot(void) { return as_snap(&snap, 0); }
static void fresh(void)
{
    memset(nor, 0xFF, sizeof nor);
    sec_pend_clear();
    sec_boot();
    open_proj = 0;
    proj_scope_read();
    live_sec = -1;
}
static void restart(void)                              /* persist_boot: the log, the open project's scope */
{
    sec_pend_clear();
    sec_boot();
    (void)slg_open_proj(open_proj);
    proj_scope_read();
}
static int open_p(uint32_t p) { return project_scope_set(p) == 0 && open_proj == p && slg.proj == p; }

/* a later firmware's records (MIDI tracks' phase 0): fu_*[j], record j's bytes, id and project (0-based) */
static uint8_t fu_b[12][256];
static uint32_t fu_n[12], fu_id[12], fu_pr[12];
/* the newest valid record of (pr, id) in the flash: its length (-1 none, 0 a clear), its bytes -> b */
static int fu_newest(uint32_t pr, uint32_t id, uint8_t *b)
{
    uint32_t s, p, bseq = 0;
    int n = -1;
    for (s = 0; s < SEC_LOG_SECTORS; s++) {
        sec_shead_t sh;
        memcpy(&sh, nor + slg_off(s), sizeof sh);
        if (sh.magic != SEC_MAGIC || sh.hcrc != st_crc32(&sh, 12))
            continue;
        for (p = SEC_HEAD; p + SEC_HEAD <= SEC_SECT;) {
            sec_rhead_t h;
            memcpy(&h, nor + slg_off(s) + p, sizeof h);
            if (h.magic != SEC_RMAGIC || h.len > SEC_REC_MAX || p + SEC_HEAD + h.len > SEC_SECT)
                break;
            if (h.state == 0x00u && h.proj == pr && h.id == id && (n < 0 || h.seq > bseq) &&
                slg_rcrc(&h, nor + slg_off(s) + p + SEC_HEAD) == h.crc)
                bseq = h.seq, n = h.len, memcpy(b, nor + slg_off(s) + p + SEC_HEAD, h.len);
            p += SEC_ALIGN(SEC_HEAD + h.len);
        }
    }
    return n;
}
/* the records of project-to-be `from` (0: fu 0..9, 1: fu 10..11) in project pr: all there byte for byte (want), or none */
static int fu_all(uint32_t from, uint32_t pr, int want)
{
    static uint8_t b[SEC_REC_MAX];
    uint32_t j;
    for (j = from ? 10u : 0u; j < (from ? 12u : 10u); j++) {
        int n = fu_newest(pr, fu_id[j], b);
        if (want ? n != (int)fu_n[j] || memcmp(b, fu_b[j], fu_n[j]) : n > 0)
            return 0;
    }
    return 1;
}

#ifdef OPENPRJ
#include "openprj_test.h"
#endif
int main(void)
{
#ifdef OPENPRJ
    t_openprj();
    printf("openprj test %s\n", bad ? "FAILED" : "passed");
    return bad != 0;
#endif
    uint32_t i, k, ok;
    int rc;
#if FELUCCA_AUTO
    (void)auto_for(&proj_tmp.cur, 1); (void)auto_for(&sec_stage_p, 1); (void)auto_for(&got, 1); auto_init();
#endif
    sec_pend_clear();
    fresh();
#if PROJ_SLOTS < 16u
    /* ---- a step with few projects (MEMORY PROJECTS 2 or 4; SD card mode 1, the user 2026-10-25: the card, the web app
     * and the iOS app keep the others): a project past PROJ_SLOTS is never opened, cleared or listed; one project may
     * fill the whole log */
    make(1), take(1);
    ok = state_save() == 0;
    project_save(0);
    ok &= !strcmp(last_msg, "SAVED") && scene_is(0, 1) && state_is(1);
    check("few projects: the work saved as its state, stored as scene A", ok);
    ok = !open_p(PROJ_SLOTS) && open_proj == 0u && slg.proj == 0u && scene_is(0, 1) && state_is(1);
    check("... the project past PROJ_SLOTS refused: project 1 still open, as it was", ok);
    snapshot();
    ok = project_clear(PROJ_SLOTS) != 0 && as_snapshot();
    check("... the project past PROJ_SLOTS not cleared (none kept): project 1's records byte for byte", ok);
    check("... only project 1 listed", project_slot_used(0) && !project_slot_used(1) && !project_slot_used(15));
    restart();
    check("... a restart: project 1, its state and scene A", open_proj == 0u && scene_is(0, 1) && state_is(1));
    for (i = 1, rc = 0; i < SEC_IDS && rc == 0; i++) {   /* dense scenes (every step busy, none shared) until refused */
        uint32_t j;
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
    printf("one project: %u busy scenes stored, then \"%s\"; MEM %u %%\n", i - 1u, last_msg, slg_used_pct());
    check("... the log full of the one project: refused, its state and scene A whole", (rc != 0 || i == SEC_IDS) &&
          state_is(1) && scene_is(0, 1));
    printf("project scope test %s\n", bad ? "FAILED" : "passed");
    return bad != 0;
#endif
    /* ---- a project's state and scenes are its own */
    make(1), take(1);
    ok = state_save() == 0;
    project_save(0);                                   /* scene A */
    ok &= !strcmp(last_msg, "SAVED") && scene_is(0, 1) && state_is(1) && npat() == 4u;
    check("project 1: the work saved as its state, stored as scene A (4 patterns)", ok);
    ok = open_p(1) && !project_used(0) && !slg_has(SEC_ID_STATE) && npat() == 0u && state_load() == 0;
    check("project 2 opened: no state, no scene, no pattern; the work untouched", ok && same_as((proj_capture(&got, &gotd), sec_canon(&got), &got), 1));
    make(2), take(2);
    ok = state_save() == 0;
    project_save(0);
    make(3), take(3);
    project_save(2);                                   /* scene C */
    ok &= scene_is(0, 2) && scene_is(2, 3) && state_is(2) && npat() == 8u;
    check("project 2: its own state, scenes A and C, 8 patterns", ok);
    ok = open_p(0) && scene_is(0, 1) && !project_used(2) && state_is(1) && npat() == 4u;
    check("project 1 again: its state and scene A as they were, project 2's scene C not there", ok);
    ok = open_p(1) && scene_is(0, 2) && scene_is(2, 3) && state_is(2) && npat() == 8u;
    check("project 2 again: as it was", ok);
    /* ---- nothing done in project 2 touches project 1 */
    (void)open_p(0);
    snapshot();
    (void)open_p(1);
    for (k = 0, ok = 1; k < 24u; k++) {
        make(4u + k % 8u);
        project_save(k % 4u);                          /* scenes stored over and over (copy-on-write, NO FREE PATTERN too) */
        if (k % 3u == 0u) {
            take(4u + k % 8u);
            ok &= state_save() == 0;
        }
        if (k % 5u == 0u)
            (void)pat_write(k % NTRK, k % PAT_N, 0);   /* a pattern cleared */
        if (k % 7u == 0u)
            (void)pat_store_slot(k % NTRK, (k + 3u) % PAT_N);   /* the working copy into a slot */
        if (k % 11u == 0u)
            (void)sec_scene_clear(k % SEC_IDS);
        if (k % 9u == 0u) {
            arrangement.count = 2, arrangement.entry[0].scene = 0, arrangement.entry[1].scene = 2;
            ok &= sec_song_put_all(&arrangement) == 0;
        }
    }
    ok &= project_clear(1) == 0 && !project_used(0) && npat() == 0u && !slg_has(SEC_ID_STATE) && !slg_has(SEC_ID_SONG);
    check("24 stores, clears, pattern writes, state saves, a chain and the whole project cleared in project 2", ok);
    {   /* a cleared project's name goes with it, the others' stay (2026-10-24: "HAPPY ENDING" stayed on an empty slot) */
        char b[SEC_NAME_LEN + 1];
        ok = sec_name_set(5, "HAPPY ENDING") == 0 && sec_name_set(6, "KEEP") == 0 && project_clear(5) == 0;
        sec_name(5, b);
        ok &= !b[0];
        sec_name(6, b);
        check("DELETE: the project's name cleared, another project's kept", ok && !strcmp(b, "KEEP"));
    }
    check("... project 1's records byte for byte as before", open_p(0) && as_snapshot() && scene_is(0, 1) && state_is(1));
    /* ---- the arena across a switch */
    make(9), take(9);
    song.playing = 1;
    section_store(5);                                  /* (SAVE + key while playing: the arena) */
    song.playing = 0;
    ok = sec_pend_has(5) && !slg_has(5);
    ok &= open_p(1) && !project_used(5) && open_p(0) && !sec_pend_has(5) && scene_is(5, 9);
    check("a scene stored while playing waits in the arena: written to project 1's log before project 2 opens", ok);
    /* ---- the song chain and the BARS are the project's */
    arrangement.count = 3;
    arrangement.entry[0].scene = 0, arrangement.entry[1].scene = 5, arrangement.entry[2].scene = 0;
    arrangement.entry[0].bars = 4;
    scene_bars[5] = 8;
    check("the song chain and the scenes' BARS written in project 1", sec_song_put_all(&arrangement) == 0 && sec_sbars_put() == 0);
    ok = open_p(1);                                    /* (no chain of its own: no song; every scene's BARS AUTO) */
    check("... project 2 opened: no song (no record), every scene's BARS AUTO", ok && arrangement.count == 0u && scene_bars[5] == 0u);
    arrangement.count = 1, arrangement.entry[0].scene = 0;
    ok = sec_song_put_all(&arrangement) == 0 && open_p(0);
    check("... a chain written in project 2; project 1 opened: its chain and BARS", ok && arrangement.count == 3u && arrangement.entry[1].scene == 5u &&
          arrangement.entry[0].bars == 4u && scene_bars[5] == 8u);
    check("... project 2 again: its own chain", open_p(1) && arrangement.count == 1u);
    /* ---- a restart opens the project the settings say */
    open_proj = 0;
    restart();
    ok = slg.proj == 0u && scene_is(0, 1) && scene_is(5, 9) && arrangement.count == 3u && state_is(1);
    open_proj = 1;
    restart();
    ok &= slg.proj == 1u && !project_used(5) && arrangement.count == 1u;
    check("a restart: the open project (the settings') with its scenes, state and chain", ok);
    /* ---- DELETE from another project */
    make(10), take(10);
    ok = open_p(1);
    rc = state_save();
    project_save(1);
    check("project 2: a state and scene B stored", ok && rc == 0 && !strcmp(last_msg, "SAVED") && scene_is(1, 10));
    {   /* a live pattern of project 1 (issue 142: tag 0x10 | p), made from its saved record: kept across opens, cleared by DELETE */
        uint8_t lr[40];
        uint32_t b;
        ok = open_p(0);
        b = slg_base_of(SEC_ID_PAT0 + 3u);
        memset(lr, 0x5A, sizeof lr);
        memcpy(lr, &b, 4);
        ok &= slg_put(SLG_LVX(SEC_ID_PAT0 + 3u), lr, sizeof lr, 0) == 0 && open_p(1) && !slg_has(SLG_LVX(SEC_ID_PAT0 + 3u)) && open_p(0) &&
              slg_live_ok(SEC_ID_PAT0 + 3u) && open_p(1);
        check("a live pattern of project 1: kept across another project's open, not seen there", ok);
    }
    rc = project_clear(0);
    check("DELETE of project 1 from project 2: done, project 2 still open and whole", rc == 0 && open_proj == 1u && scene_is(1, 10) && state_is(10));
    ok = open_p(0);
    check("... project 1 opened: empty (no scene, pattern, state or chain)", ok && !project_used(0) && !project_used(5) && npat() == 0u &&
          !slg_has(SEC_ID_STATE) && !slg_has(SEC_ID_SONG) && arrangement.count == 0u);
    check("... its live pattern cleared too", !slg_has(SLG_LVX(SEC_ID_PAT0 + 3u)) && !project_slot_used(0));
    /* ---- SAVE into another slot: a save as (the user, 2026-10-25: "copy everything") */
    fresh();
    make(11), take(11);
    ok = state_save() == 0;
    project_save(0);                                   /* scene A */
    make(12), take(12);
    project_save(2);                                   /* scene C */
    arrangement.count = 2, arrangement.entry[0].scene = 0, arrangement.entry[1].scene = 2;
    scene_bars[2] = 4;
    ok &= sec_song_put_all(&arrangement) == 0 && sec_sbars_put() == 0;
    k = npat();
    snapshot_to(&snap2);                               /* project 1 as saved */
    make(13), take(13);                                /* the work, changed since */
    ok &= project_save_as(3) == 0 && open_proj == 3u && slg.proj == 3u && state_save() == 0;
    check("save as from project 1 into the empty project 4: done, project 4 open", ok);
    ok = as_snap(&snap2, 1) && scene_is(0, 11) && scene_is(2, 12) && npat() == k && arrangement.count == 2u &&
         arrangement.entry[1].scene == 2u && scene_bars[2] == 4u && state_is(13) && project_slot_used(3) && !slg_has(SEC_ID_SAVEAS);
    check("... project 4: every record of project 1 (scenes, patterns, chain, BARS), the work as its state, no marker", ok);
    restart();
    check("... a restart: the same", slg.proj == 3u && as_snap(&snap2, 1) && scene_is(2, 12) && arrangement.count == 2u && state_is(13));
    check("... project 1 as it was (its own state, not the work)", open_p(0) && as_snap(&snap2, 0) && state_is(11));
    ok = open_p(1);                                    /* project 2: its own state, scenes B and D, a chain */
    make(14), take(14);
    ok &= state_save() == 0;
    project_save(1);
    make(15);
    project_save(3);
    arrangement.count = 1, arrangement.entry[0].scene = 3;
    ok &= sec_song_put_all(&arrangement) == 0 && project_used(1) && project_used(3) && open_p(0);
    make(16), take(16);
    ok &= project_save_as(1) == 0 && state_save() == 0;
    check("save as from project 1 into project 2 (which held a state, scenes B and D, a chain): done", ok && open_proj == 1u);
    ok = !project_used(1) && !project_used(3) && as_snap(&snap2, 1) && scene_is(0, 11) && scene_is(2, 12) && npat() == k &&
         arrangement.count == 2u && state_is(16);
    check("... project 2: its old scenes, patterns and chain gone, project 1's there, the work as its state", ok);
    snapshot_to(&snap);
    make(17), take(17);
    ok = state_save() == 0 && as_snap(&snap, 1) && state_is(17) && !slg_has(SEC_ID_SAVEAS);
    check("SAVE into the open project: its state only, the rest as it was", ok);
    for (k = 0; k < 2u; k++) {   /* a power cut anywhere in a save as: the target reads as it was or as the whole copy, the
                                  * source whole (k 1: two dense scenes more, stored over and over: the copy compacts the log on its way) */
        static uint8_t img[sizeof nor];
        uint32_t n, olds = 0, news = 0, all = 1, done = 0, j, d;
        fresh();
        for (d = 0; d < 12u * k; d++) {           /* (stored over and over: the sectors full of dead records) */
            host_tracks_init();
            for (i = 0; i < NTRK; i++) {
                trk[i].p[P_SLEN] = NSTEP;
                for (j = 0; j < NSTEP; j++)
                    memset(&trk[i].step[j], (int)(1u + (d * 7u + j + i) % 200u), sizeof trk[i].step[j]);
            }
            memset(pat_cur, PAT_NONE, NTRK);
            project_save(8u + d % 2u);
        }
        make(18);
        ok = state_save() == 0;
        project_save(0);
        make(19);
        project_save(1);
        arrangement.count = 2, arrangement.entry[0].scene = 1, arrangement.entry[1].scene = 0;
        ok &= sec_song_put_all(&arrangement) == 0 && open_p(2);
        make(20);
        ok &= state_save() == 0;
        project_save(4);
        project_save(5);
        ok &= open_p(2);
        snapshot_to(&snap);                            /* the target as it was */
        ok &= open_p(0);
        snapshot_to(&snap2);                           /* the source */
        memcpy(img, nor, sizeof nor);
        for (n = 1; ok && !done && n < 20000u; n++) {
            int o, w;
            memcpy(nor, img, sizeof nor);
            open_proj = 0;
            restart();
            cut_in = (int)n, erases = 0;
            (void)project_save_as(2);
            done = cut_in > 0;                         /* (the cut never came: the save as went through) */
            d = erases;
            cut_in = -1;
            open_proj = 0;                             /* (the settings: still the source) */
            restart();
            w = open_p(0) && as_snap(&snap2, 0);
            w &= open_p(2) && !slg_has(SEC_ID_SAVEAS);
            o = as_snap(&snap, 0);
            w &= o || as_snap(&snap2, 0);
            olds += (uint32_t)o, news += (uint32_t)!o;
            if (!w)
                printf("cut at the %u-th write: a mix\n", n);
            all &= (uint32_t)w;
        }
        printf("save as cut at each of %u writes (%u sectors erased by the whole one): %u read the old target, %u the whole copy; MEM %u %%\n", n - 1u, d, olds, news, slg_used_pct());
        check("... a cut at every write: the target its old self or the whole copy, never a mix; the source whole", ok && all && done && olds && news);
    }
    {   /* MEM FULL: the copy does not fit, nothing written */
        uint32_t j;
        fresh();
        ok = open_p(3);
        make(2);
        ok &= state_save() == 0;
        project_save(0);
        ok &= open_p(0);
        for (i = 0, rc = 0; i < SEC_IDS && rc == 0; i++) {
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
        ok &= open_p(3);
        snapshot_to(&snap);
        ok &= open_p(0);
        k = slg_used_pct();
        rc = project_save_as(3);
        check("save as of a project that fills the log: MEM FULL, project 1 still open, nothing written",
              ok && rc == 1 && open_proj == 0u && slg.proj == 0u && slg_used_pct() == k && !slg_has(SEC_ID_SAVEAS));
        check("... project 4 as it was", open_p(3) && as_snapshot());
    }
    /* ---- MEM FULL counts every project */
    fresh();
    for (i = 0, rc = 0; i < SEC_IDS && rc == 0; i++) {   /* project 1 fills the log with dense scenes (every step busy, none shared) */
        uint32_t j;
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
    printf("project 1: %u busy scenes stored, then \"%s\"; MEM %u %%\n", i - 1u, last_msg, slg_used_pct());
    check("project 1 fills the log: MEM FULL (or no free pattern) after a few scenes", i > 4u && (!strcmp(last_msg, "MEM FULL") || !strncmp(last_msg, "T", 1)));
    k = slg_used_pct();
    ok = open_p(1);
    check("... project 2 opened: the gauge the same", ok && slg_used_pct() == k);
    {   /* a dense scene of project 2's (as project 1's: the reserve would not be left): refused */
        uint32_t j;
        host_tracks_init();
        for (k = 0; k < NTRK; k++) {
            trk[k].p[P_SLEN] = NSTEP;
            for (j = 0; j < NSTEP; j++)
                memset(&trk[k].step[j], (int)(1u + (300u + j + k) % 200u), sizeof trk[k].step[j]);
        }
        memset(pat_cur, PAT_NONE, NTRK);
    }
    take(20);
    project_save(0);
    check("... a dense scene stored in project 2: refused (the log is full of project 1's)", strcmp(last_msg, "SAVED") != 0);
    rc = project_clear(0);
    project_save(0);
    check("... project 1 cleared from project 2: the store goes in", rc == 0 && !strcmp(last_msg, "SAVED") && scene_is(0, 20));
    {   /* MIDI tracks' phase 0: a later firmware's ids (226..255, never indexed here) are a project's as the others: a save as
         * copies them, DELETE clears them, a restart and compactions keep them byte for byte */
        uint32_t j, c3 = 1, c0 = 1;
        fresh();
        ok = open_p(0);
        make(21), take(21);
        ok &= state_save() == 0;
        project_save(0);
        for (j = 0; j < 12u; j++) {                    /* project 1's ids 226..235, project 2's 226..227 */
            uint32_t pr = j < 10u ? 0u : 1u, id = SLG_IDS + (j < 10u ? j : j - 10u), n = 30u + 17u * j, b;
            for (b = 0; b < n; b++)
                fu_b[j][b] = (uint8_t)(j * 37u + b * 5u);
            fu_n[j] = n, fu_id[j] = id, fu_pr[j] = pr;
            ok &= slg_make_room(SEC_ALIGN(SEC_HEAD + n), SLG_IDS) == 0 && slg_append_rawp(id, pr, slg.seq++, fu_b[j], n) == 0;
        }
        restart();
        check("a later firmware's records (ids 226..235) in project 1, two in project 2: there after a restart",
              ok && fu_all(0u, 0u, 1) && fu_all(1u, 1u, 1) && project_slot_used(1));
        {   /* a power cut at every write of the save as: project 4 holds none of them or all, the sources whole */
            static uint8_t img[sizeof nor];
            uint32_t n, all = 1, done = 0, olds = 0, news = 0;
            memcpy(img, nor, sizeof nor);
            for (n = 1; !done && n < 5000u; n++) {
                int o, w;
                memcpy(nor, img, sizeof nor);
                open_proj = 0;
                restart();
                cut_in = (int)n;
                (void)project_save_as(3);
                done = cut_in > 0;
                cut_in = -1;
                open_proj = 0;
                restart();
                o = fu_all(0u, 3u, 0);
                w = (o || fu_all(0u, 3u, 1)) && fu_all(0u, 0u, 1) && fu_all(1u, 1u, 1);
                olds += (uint32_t)o, news += (uint32_t)!o;
                all &= (uint32_t)w;
            }
            check("... a save as cut at every write: project 4 none of them or all of them, projects 1 and 2 whole",
                  all && done && olds && news);
            memcpy(nor, img, sizeof nor);
            open_proj = 0;
            restart();
        }
        ok = project_save_as(3) == 0 && open_proj == 3u;
        restart();
        check("save as into project 4: project 1's later firmware's records copied (bytes as they are), project 1 and 2 kept",
              ok && fu_all(0u, 3u, 1) && fu_all(0u, 0u, 1) && fu_all(1u, 1u, 1));
        ok = open_p(0) && project_clear(0) == 0;
        restart();
        check("DELETE project 1: its later firmware's records cleared (the slot empty after a restart), project 4's and 2's kept",
              ok && fu_all(0u, 0u, 0) && !project_slot_used(0) && fu_all(0u, 3u, 1) && fu_all(1u, 1u, 1));
        for (i = 0, erases = 0; i < 60u; i++) {        /* stores in project 1 again: compactions */
            uint32_t q;
            host_tracks_init();
            for (k = 0; k < NTRK; k++) {
                trk[k].p[P_SLEN] = NSTEP;
                for (q = 0; q < NSTEP; q++)
                    memset(&trk[k].step[q], (int)(1u + (i * 7u + q + k) % 200u), sizeof trk[k].step[q]);
            }
            memset(pat_cur, PAT_NONE, NTRK);
            project_save(i % 3u);
            if (i % 9u == 0u)
                restart();
            c3 &= fu_all(0u, 3u, 1) && fu_all(1u, 1u, 1);
            c0 &= fu_all(0u, 0u, 0);
        }
        check("... 60 dense stores after (compactions, restarts): project 4's and 2's kept byte for byte, project 1's never back",
              c3 && c0 && erases > 4u);
    }
    printf("project scope test %s\n", bad ? "FAILED" : "passed");
    return bad != 0;
}
