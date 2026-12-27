/* SPDX-License-Identifier: GPL-3.0-only */
/* Song sections A..H / A..P (FELUCCA_SECTIONS 8 / 16, registry.h SEC_LOGGED), included by project.c for the
 * firmware. User design (2026-10-06): fixed names A..P in banks of 4, stored compressed (sec_codec.c) in one
 * shared log (sec_log.c, the old project slots' 32 KiB), a MEM gauge, MEM FULL refuses a new section but the
 * playing one can always be saved, an empty section costs nothing. A section is what a project slot was
 * (PROJECT page SAVE / LOAD, SAVE + key in the song layer, the song's chain).
 *
 * RAM: no section is kept whole any more (FELUCCA_SECTIONS 4 kept four, 14.5 KiB of .noinit):
 *   - the pending arena (.noinit, survives a warm reset): sections stored while playing, compressed, written to
 *     the log once the transport stops and nothing sounds (a flash write stops the audio);
 *   - the stage (pool): the next section the audio ISR will apply (the song's next part, a live jump), decoded
 *     ahead by the main loop (sec_service), so a section starts exactly on its bar.
 * Old projects (FUN* in the A/B project objects at 0x97000..0x9EFFF) move into the log as A..D at the first
 * start (sec_migrate: each project's record goes into its stale copy's sector before its current copy is erased;
 * cut anywhere, the next start goes on). Motion (FELUCCA_MOTION): each section's record carries its motion
 * (sec_codec.c SEC_MOT, power-cut safe and counted in the gauge with it; the reserve is a record with the most
 * motion); an old slot's motion (motion_flash.c, beside it in its sector) moves into its section. */
#if !FELUCCA_FLASH
#error "FELUCCA_SECTIONS 8 / 16 keep the sections in flash (FELUCCA_FLASH)"
#endif
#define SEC_IDS FELUCCA_SECTIONS
#include "sec_codec.c"
#define SLG_BUF_ATTR __attribute__((section(".noinit")))   /* (scratch: the old slots' .noinit room) */
#if FELUCCA_SL24_SAFE
#define SLG_KEPT(s) st_kept(SEC_LOG_BASE + (s) * SEC_SECT)  /* (another firmware's project there: sl24_guard.c) */
#define SEC_OLD(s, h) (!SLG_KEPT(s) && !st_read(slg_off(s), &(h), sizeof(h)) && (h).magic == ST_MAGIC)
#else
#define SEC_OLD(s, h) (!st_read(slg_off(s), &(h), sizeof(h)) && (h).magic == ST_MAGIC)
#endif
#include "sec_log.c"

#define SEC_ARENA 8192u                                /* (typical sections: ~0.5 KiB compressed) */
#if FELUCCA_AUTO
#define SEC_PEND_PAT (2u * SEC_IDS)                    /* (and each section's step extras: SEC_IDS + id, stepx_log.c) */
#else
#define SEC_PEND_PAT SEC_IDS
#endif
#if FELUCCA_PATTERNS
#define SEC_PEND_FX (SEC_PEND_PAT + 64u)               /* (and the patterns: SEC_PEND_PAT + 16 x track + slot, pat.c) */
#else
#define SEC_PEND_FX SEC_PEND_PAT
#endif
#define SEC_PEND_DL (SEC_PEND_FX + SEC_IDS)            /* (and each section's FX record: SEC_PEND_FX + id, fx_rec_log.c) */
#if FELUCCA_PATTERNS
#define SEC_PEND_LV (SEC_PEND_DL + SEC_IDS)            /* (and its drum lane LFO record: SEC_PEND_DL + id, dlfo_rec_log.c) */
#define SEC_PEND_N (SEC_PEND_LV + 64u)                 /* (and the live patterns: SEC_PEND_LV + 16 x track + slot, their base stamp
                                                        * first, written when the record goes into the log; pat.c) */
#else
#define SEC_PEND_N (SEC_PEND_DL + SEC_IDS)             /* (and its drum lane LFO record: SEC_PEND_DL + id, dlfo_rec_log.c) */
#endif
typedef struct {
    uint32_t magic, sum;
    uint16_t len[SEC_PEND_N], off[SEC_PEND_N];         /* per section: its pending record (len 0: none) */
    uint32_t used;
    uint8_t data[SEC_ARENA];
} sec_pend_t;
#define SEC_PEND_MAGIC 0x444E4550u                     /* "PEND" */
static sec_pend_t sec_pend __attribute__((section(".noinit")));
static project_t sec_stage_p __attribute__((section(".pool")));
static dlrec_t sec_stage_d;
/* a section record on its way to or from the log (sec_rbuf), and the working project captured for the autosave and
 * the snapshots (project.c autosave_buf) share one buffer: each is filled and done with inside one main-loop call
 * (autosave_tick, persist_flush_now, sn_write, sn_load, the editor's SL24 export; a section's store, read, staging, a
 * backup's chunk), never across one, and no path with the work captured reads or writes a record here (they use
 * SN_REC = proj_tmp, sx_rbuf, fxr_rbuf, dlr_rbuf, st_buf). Neither the audio ISR nor CPU1 touches either */
typedef union {
    uint8_t rec[SEC_REC_MAX];
    project_t work;
} sec_rb_t;
#if STG_LEND
#define STG_O_RB STG_E_TMP                             /* in the STORAGE reserve (seq/undo.c stg_p) */
#define STG_E_RB (STG_O_RB + STG_AL(sizeof(sec_rb_t)))
#define sec_rb (*(sec_rb_t *)stg_p(STG_O_RB))
#define SEC_RB_AT ((const project_t *)stg_a(STG_O_RB))  /* (the autosave's buffer, its address alone: nothing taken) */
#else
static sec_rb_t sec_rb __attribute__((section(".pool"), aligned(4)));
#endif
#define sec_rbuf (sec_rb.rec)
#define SEC_RB_WORK sec_rb.work                        /* (project.c autosave_buf) */
_Static_assert(sizeof proj_tmp >= SEC_REC_MAX, "a section record is received into proj_tmp (ed_backup.c)");
static dlrec_t sec_tmp_dl;
static volatile int8_t sec_stage_id = -1;              /* the section the stage holds (ready for the ISR), -1 none */
static uint32_t sec_gen, sec_stage_gen;                /* a store changes gen: a staged copy of it is decoded again */
static uint32_t sec_misses;                            /* the ISR wanted a section not staged (kept playing) */
static uint8_t sec_bank;                               /* the bank the song layer's keys play / store (0..SEC_IDS/4-1) */

static uint32_t sec_pend_sum(void) { return proj_hash(&sec_pend.len, sizeof sec_pend - 8u); }
static int sec_pend_ok(void) { return sec_pend.magic == SEC_PEND_MAGIC && sec_pend.sum == sec_pend_sum() && sec_pend.used <= SEC_ARENA; }
static void sec_pend_seal(void) { sec_pend.magic = SEC_PEND_MAGIC; sec_pend.sum = sec_pend_sum(); }
static void sec_pend_clear(void) { memset(&sec_pend, 0, sizeof sec_pend - SEC_ARENA); sec_pend_seal(); }
static int sec_pend_has(uint32_t id) { return id < SEC_PEND_N && sec_pend.len[id]; }
static void sec_pend_del(uint32_t id)
{
    uint32_t i, o, n;
    if (!sec_pend_has(id))
        return;
    o = sec_pend.off[id], n = sec_pend.len[id];
    for (i = o; i + n < sec_pend.used; i++)            /* (down: the arena's later records; no memmove here) */
        sec_pend.data[i] = sec_pend.data[i + n];
    sec_pend.used -= n;
    sec_pend.len[id] = 0;
    for (i = 0; i < SEC_PEND_N; i++)
        if (sec_pend.len[i] && sec_pend.off[i] > o)
            sec_pend.off[i] = (uint16_t)(sec_pend.off[i] - n);
    sec_pend_seal();
}
static int sec_pend_put(uint32_t id, const uint8_t *r, uint32_t n)    /* 0 ok, 1 no room */
{
    sec_pend_del(id);
    if (sec_pend.used + n > SEC_ARENA)
        return 1;
    memcpy(sec_pend.data + sec_pend.used, r, n);
    sec_pend.off[id] = (uint16_t)sec_pend.used;
    sec_pend.len[id] = (uint16_t)n;
    sec_pend.used += n;
    sec_pend_seal();
    return 0;
}

/* section s's records in the arena (its own, its FX and LFO records) dropped */
static void sec_pend_drop(uint32_t s)
{
    sec_pend_del(SEC_PEND_DL + s);
    sec_pend_del(SEC_PEND_FX + s);
    sec_pend_del(s);
}
/* log record id -> buf (max bytes: a longer one is none), its length (0 none): the arena's copy (index pi; SEC_PEND_N:
 * none) when there is one, else the log's (no record there is longer than SEC_REC_MAX: sec_log.c) */
static uint32_t sec_fetch(uint32_t pi, uint32_t id, uint8_t *buf, uint32_t max)
{
    int n;
    if (sec_pend_has(pi)) {
        if (sec_pend.len[pi] > max)
            return 0;
        memcpy(buf, sec_pend.data + sec_pend.off[pi], sec_pend.len[pi]);
        return sec_pend.len[pi];
    }
    n = flash_ok && slg_has(id) && slg.alen[id] <= max ? slg_get(id, buf) : 0;
    return n > 0 ? (uint32_t)n : 0u;
}
static int project_used(uint32_t s) { s %= SEC_IDS; return sec_pend_has(s) || slg_has(s); }
static uint32_t sec_ready(void)
{
    uint32_t i, m = 0;
    for (i = 0; i < SEC_IDS; i++)
        m |= (uint32_t)project_used(i) << i;
    return m;
}
#if FELUCCA_AUTO
#include "stepx_log.c"         /* the extras record (the automation past the motion form) beside each section's */
/* section s was read into p from its record (key: the record's hash): its extras into p's store (the arena's, else
 * the log's) */
static int sx_sec_read(uint32_t s, const project_t *p, uint32_t key)
{
    auto_store_t *m;
    if (sec_pend_has(SEC_IDS + s)) {
        if ((m = auto_for(p, 1)) != 0) {
            if (m->psum != p->sum)
                auto_store_clear(m);
            m->psum = p->sum;
            (void)sx_from_rec(sec_pend.data + sec_pend.off[SEC_IDS + s], sec_pend.len[SEC_IDS + s], key, m);
        }
    } else
        sx_log_get(SX_ID0 + s, key, p);
    return 1;
}
#define SX_SEC_READ(s, p, key) sx_sec_read(s, p, key)
#else
#define SX_SEC_READ(s, p, key) 1
#endif
#include "../../fx/fx_rec_log.c"        /* the FX slots' record: a record of its own beside each section's */
#include "dlfo_rec_log.c"                /* the drum lanes' LFO record: one more beside each section's */
static uint32_t sec_last_n = 500;                     /* (the MEM gauge: the last stored size, sec_mem) */
#if FELUCCA_PATTERNS
static uint8_t proj_rx;                                /* a recall coming in (ed_openprj.c): the autosave waits */
#endif
#include "pat.c"               /* per-track patterns and scenes: a scene flattened as it is read (every build) */
/* section s -> p and its drum record d; 0 empty or unreadable. A scene: its patterns put in (pat.c) */
static int sec_read(uint32_t s, project_t *p, dlrec_t *d)
{
    const uint8_t *r = sec_rbuf;
    uint32_t key;
    int n;
    s %= SEC_IDS;
#if FELUCCA_PATTERNS
    if (p == &sec_stage_p) {
        pat_left_service();                            /* (an outgoing pattern still in the stage: kept first) */
        pat_staged = 0;                                /* (the launches staged there: again, pat_service) */
    }
#endif
    if (sec_pend_has(s))
        r = sec_pend.data + sec_pend.off[s], n = sec_pend.len[s];
    else
        n = flash_ok ? slg_get(s, sec_rbuf) : 0;
    if (n <= 0 || !sec_decode(r, (uint32_t)n, p, d))
        return 0;
    key = proj_hash(r, (uint32_t)n);                   /* (its extras' and FX record's key: before a scene's patterns */
#if FELUCCA_PATTERNS                                   /*  are read over it in sec_rbuf) */
    {
        uint8_t *b = pat_refs_of(p);
        if (b)
            memset(b, PAT_NONE, NTRK);                 /* (a section: no source; a scene: its patterns) */
        if (b && (r[0] & SEC_SCN))
            memcpy(b, r + n - 4, NTRK);
    }
#endif
    if (r[0] & SEC_SCN)
        pat_flatten(p, r + n - 4);                     /* (a scene: no step extras of its own; its FX record, as a */
    else if (!SX_SEC_READ(s, p, key))                  /* section's: the FX set-up belongs to the scene) */
        return 0;
    fxr_sec_read(s, p, key);                           /* its FX record (fx_rec_log.c) */
    dlr_sec_read(s, p, key);                           /* its drum lane LFO record (dlfo_rec_log.c) */
    return 1;
}
#if FELUCCA_ARRANGER
/* the song chain past the settings record's 16 parts: the whole chain in the log (id SEC_ID_SONG: count, loop, 2
 * spare bytes, the parts), paired with the settings record by a tag (a hash of the record, never 0). Saved first,
 * then the settings record with its tag: a save cut between the two finds the old tag, so the old chain, whole. */
static uint32_t sec_song_bytes(const arr_config_t *c, uint8_t *b)
{
    uint32_t i;
    b[0] = c->count, b[1] = c->loop, b[2] = b[3] = 0;
    for (i = 0; i < c->count; i++)
        b[4u + 2u * i] = c->entry[i].scene, b[5u + 2u * i] = c->entry[i].bars;
    return 4u + 2u * c->count;
}
static uint32_t sec_song_tag(const uint8_t *b, uint32_t n)
{
    uint32_t h = proj_hash(b, n);
    h = (h ^ h >> 16) & 0xFFFFu;
    return h ? h : 1u;
}
/* -> 0 saved (*tag: the settings record's tag; 0 when the chain fits the record and the log's copy is cleared),
 * 1 MEM FULL, -1 flash */
static int sec_song_put(const arr_config_t *c, uint16_t *tag)
{
    uint8_t b[4u + 2u * ARR_STEPS];
    uint32_t n = sec_song_bytes(c, b);
    int rc;
    *tag = 0;
    if (c->count <= ARR_REC_STEPS)
        return slg_put(SEC_ID_SONG, b, 0, 0) < 0 ? -1 : 0;
    rc = slg_put(SEC_ID_SONG, b, n, 0);
    if (!rc)
        *tag = (uint16_t)sec_song_tag(b, n);
    return rc;
}
/* the settings record said tag: the log's chain replaces c when it is the one tagged and valid in this build (1) */
static int sec_song_get(arr_config_t *c, uint16_t tag)
{
    arr_config_t t;
    uint32_t i;
    int n = tag ? slg_get(SEC_ID_SONG, sec_rbuf) : 0;
    if (n < 4 || (uint32_t)n != 4u + 2u * sec_rbuf[0] || sec_rbuf[0] > ARR_STEPS || sec_song_tag(sec_rbuf, (uint32_t)n) != tag)
        return 0;
    arr_defaults(&t);
    t.count = sec_rbuf[0], t.loop = sec_rbuf[1];
    for (i = 0; i < t.count; i++)
        t.entry[i].scene = sec_rbuf[4u + 2u * i], t.entry[i].bars = sec_rbuf[5u + 2u * i];
    if (!arr_stored_ok(&t))
        return 0;
    *c = t;
    return 1;
}
#if FELUCCA_PATTERNS
/* format 2 (docs/PROJECTS-DESIGN.md): the open project's whole chain is its record (id SEC_ID_SONG: count, loop, 2 spare
 * bytes, the parts; none: no record), no tag, nothing of it in the settings record. 0 ok, 1 MEM FULL, -1 flash */
static int sec_song_put_all(const arr_config_t *c)
{
    uint8_t b[4u + 2u * ARR_STEPS];
    uint32_t n = sec_song_bytes(c, b);
    if (!c->count)
        return slg_put(SEC_ID_SONG, b, 0, 0) < 0 ? -1 : 0;
    return slg_put(SEC_ID_SONG, b, n, 0);
}
static int sec_song_get_all(arr_config_t *c)           /* -> c (none, or not ours: no song, count 0); 1 read */
{
    arr_config_t t;
    uint32_t i;
    int n = slg_has(SEC_ID_SONG) ? slg_get(SEC_ID_SONG, sec_rbuf) : 0;
    arr_defaults(c);
    c->count = 0;                                      /* (as a device without a settings record starts: no song yet) */
    if (n < 4 || (uint32_t)n != 4u + 2u * sec_rbuf[0] || sec_rbuf[0] > ARR_STEPS)
        return 0;
    arr_defaults(&t);
    t.count = sec_rbuf[0], t.loop = sec_rbuf[1];
    for (i = 0; i < t.count; i++)
        t.entry[i].scene = sec_rbuf[4u + 2u * i], t.entry[i].bars = sec_rbuf[5u + 2u * i];
    if (!arr_stored_ok(&t))
        return 0;
    *c = t;
    return 1;
}
#endif
/* the scenes' BARS (the user, 2026-10-21): one record of the log, id 18 (a song id every build keeps through a compaction),
 * 16 bytes, scene s's at s: 0 AUTO, 1..64. A record of another length is not ours: every scene AUTO. All AUTO: no record */
#define SEC_ID_SBARS 18u
_Static_assert(SEC_ID_SBARS > SEC_ID_SONG && SEC_ID_SBARS < 23u, "the scenes' BARS: a song id of the log, not the patterns' state or the names");
static int sec_sbars_put(void)
{
    uint8_t b[16];
    uint32_t i, any = 0;
    for (i = 0; i < 16u; i++)
        b[i] = scene_bars[i], any |= scene_bars[i];
    if (!any && !slg_has(SEC_ID_SBARS))
        return 0;
    return slg_put(SEC_ID_SBARS, b, any ? sizeof b : 0u, 0) < 0 ? -1 : 0;
}
static void sec_sbars_get(void)
{
    uint32_t i;
    int n = slg_has(SEC_ID_SBARS) ? slg_get(SEC_ID_SBARS, sec_rbuf) : 0;
    for (i = 0; i < 16u; i++)
        scene_bars[i] = n == 16 && sec_rbuf[i] <= 64u ? sec_rbuf[i] : 0u;
}
#endif
#if FELUCCA_AUTO
/* section s's record (n bytes in sec_rbuf, just put in the arena): its extras beside it (SEC_IDS + s); 0 ok */
static int sx_pend(uint32_t s, uint32_t n)
{
    const auto_store_t *m = auto_of(&proj_tmp.cur);
    uint32_t r = m ? sx_rec(proj_hash(sec_rbuf, n), m) : 0u;
    sec_pend_del(SEC_IDS + s);
    return r ? sec_pend_put(SEC_IDS + s, sx_rbuf, r) : 0;
}
#define SX_PEND(s, n) sx_pend(s, n)
#else
#define SX_PEND(s, n) 0
#endif
/* what is playing now -> sec_rbuf, its length (the audio ISR off while the tracks are read) */
static uint32_t sec_capture(void)
{
#if FELUCCA_SD_UI
    sdm_pvw_end();                                     /* (before the interrupts go: proj_capture's would be under them) */
#endif
    fm1_irq_off();
    proj_capture(&proj_tmp.cur, &sec_tmp_dl);
    fm1_irq_on();
    return sec_encode(&proj_tmp.cur, &sec_tmp_dl, sec_rbuf);
}
/* would the log take section s of n bytes (the playing one may use the reserve)? Counted on the model of the log
 * (sec_log.c sm_put; no log yet: an empty one), what waits in the arena first (it is written first) */
/* the arena's j-th entry, the patterns first as sections_write writes them, then the FX records, the sections: its
 * index; *lid its log id, SLG_IDS when the model leaves it out (none, or the step extras) */
static uint32_t sec_pend_at(uint32_t j, uint32_t *lid)
{
    uint32_t i = (j + SEC_PEND_PAT) % SEC_PEND_N;
    *lid = !sec_pend_has(i) ? SLG_IDS : i < SEC_IDS ? i :
#if FELUCCA_PATTERNS
           i >= SEC_PEND_LV ? SLG_LV0 + i - SEC_PEND_LV :
#endif
           i >= SEC_PEND_DL ? DLR_ID0 + i - SEC_PEND_DL :
           i >= SEC_PEND_FX ? FXR_ID0 + i - SEC_PEND_FX :
           i >= SEC_PEND_PAT ? SEC_ID_PAT0 + i - SEC_PEND_PAT : SLG_IDS;
    return i;
}
/* would the log take the records ids (lens bytes each, cnt; pattern ones first)? (the playing section may use the
 * reserve) Counted on the model of the log (sec_log.c sm_put; no log yet: an empty one), what waits in the arena
 * first (it is written first) */
static int sec_room_ids(const uint32_t *ids, const uint32_t *lens, uint32_t cnt, int playing)
{
    uint32_t i, j, k, lid;
    slg_model_t m;
    sm_init(&m);
    for (j = 0; j < SEC_PEND_N; j++) {
        i = sec_pend_at(j, &lid);
        for (k = 0; k < cnt && ids[k] != lid; k++)
            ;
        if (lid < SLG_IDS && k == cnt && !sm_put(&m, lid, sec_pend.len[i]))
            return 0;
    }
    for (k = 0; k < cnt; k++)
        if (!sm_put(&m, ids[k], lens[k]))
            return 0;
    return playing || sm_keep(&m);
}
static int sec_room(uint32_t s, uint32_t n, int playing) { return sec_room_ids(&s, &n, 1, playing); }
/* the MEM gauge: % used, how many more sections of the last stored size (or 500 B) fit */

static void sec_mem(uint32_t *pct, uint32_t *more)
{
    uint32_t i, j, lid, live = slg_live_bytes(), fits = 1;
    slg_model_t m;
    sm_init(&m);
    for (j = 0; j < SEC_PEND_N; j++)
        if ((i = sec_pend_at(j, &lid)), lid < SLG_IDS) {
            live += SEC_ALIGN(SEC_HEAD + sec_pend.len[i]) - (slg.at[lid] && slg.alen[lid] ? SEC_ALIGN(SEC_HEAD + slg.alen[lid]) : 0u);
            fits &= sm_put(&m, lid, sec_pend.len[i]);  /* (written first: sections_write) */
        }
    *pct = live >= SEC_ROOM ? 100u : live * 100u / SEC_ROOM;
    *more = fits ? sm_more(&m, sec_last_n, live) : 0u;    /* (counted as the stores will be: sec_room) */
}

/* ---- the project slots (PROJECT page, the song studio, the editor): stopped, written at once */
static void project_save(uint32_t slot)
{
    uint32_t s = slot % SEC_IDS, n, key;
    int rc;
    if (SAVE_WAITS_PLAY()) { ui_message("STOP BEFORE SAVE"); return; }
    n = sec_capture();
    key = proj_hash(sec_rbuf, n);                      /* (the record's: its extras', FX and LFO records' key) */
#if FELUCCA_PATTERNS
    if (!pat_store(s, !flash_ok, s == (uint32_t)live_sec))
        ui_message(flash_ok ? "SAVED" : "SAVED (RAM)");
    return;
#endif
    if (!flash_ok) {
        ui_message(sec_pend_put(s, sec_rbuf, n) || SX_PEND(s, n) || fxr_pend(s, n) || dlr_pend(s, n) ? "MEM FULL" : "SAVED (RAM)");
        sec_gen++;
        return;
    }
    rc = sec_room(s, n, s == (uint32_t)live_sec) ? slg_put(s, sec_rbuf, n, s == (uint32_t)live_sec) : 1;
#if FELUCCA_AUTO
    if (!rc)                                           /* its extras beside it (keyed by the record just written) */
        rc = sx_log_put(SX_ID0 + s, key, &proj_tmp.cur, s == (uint32_t)live_sec);
    if (!rc)
        sec_pend_del(SEC_IDS + s);
#endif
    if (!rc)                                           /* its FX record beside it (fx_rec_log.c) */
        rc = fxr_log_put(FXR_ID0 + s, key, &proj_tmp.cur, s == (uint32_t)live_sec);
    if (!rc)                                           /* its drum lane LFO record (dlfo_rec_log.c) */
        rc = dlr_log_put(DLR_ID0 + s, key, &proj_tmp.cur, s == (uint32_t)live_sec);
    if (!rc) {
        sec_pend_drop(s);
        sec_last_n = n;
        sec_gen++;
    }
    ui_message(rc == 1 ? "MEM FULL" : rc ? "SAVE ERROR" : "SAVED");
}
static void project_apply(const project_t *p, const dlrec_t *d);
#if FELUCCA_SL24_SAFE
static void sl24_load(uint32_t slot);                  /* sl24_guard.c: a slot of another firmware's */
#endif
static void project_load(uint32_t slot)
{
    if (song.playing || transport_req) { ui_message("STOP BEFORE LOAD"); return; }
    if (!sec_read(slot, &proj_tmp.cur, &sec_tmp_dl)) {
#if FELUCCA_SL24_SAFE
        sl24_load(slot);
#else
        ui_message("EMPTY SLOT");
#endif
        return;
    }
    project_apply(&proj_tmp.cur, &sec_tmp_dl);
    ui_message("LOADED");
}

/* ---- live sections (SAVE + key): stored at once into the pending arena (playing too), written when quiet */
static void section_store(uint32_t s)
{
    uint32_t n;
    s %= SEC_IDS;
    n = sec_capture();
#if FELUCCA_PATTERNS
    if (pat_store(s, 1, s == (uint32_t)live_sec || slg_has(s)))
        return;
    n = sec_last_n;
#else
    if (!sec_room(s, n, s == (uint32_t)live_sec || slg_has(s))) {
        ui_message("MEM FULL");                        /* (nothing stored: the reserve stays) */
        return;
    }
    if (sec_pend_put(s, sec_rbuf, n) || SX_PEND(s, n) || fxr_pend(s, n) || dlr_pend(s, n)) {
        sec_pend_del(s);
        ui_message("STOP TO SAVE MORE");               /* (the RAM arena is full until the next write) */
        return;
    }
#endif
    sec_last_n = n;
    sec_gen++;
    live_sec = (int8_t)s;
    sec_dirty |= (uint16_t)(1u << s);
}
static void section_load(uint32_t s)                   /* stopped: the section is the loop now */
{
    s %= SEC_IDS;
#if FELUCCA_PATTERNS
    if (!project_used(s))
        return;
    (void)pat_leave_all();                             /* (the tracks' edits kept as their live patterns first: issue 142) */
#endif
    if (!sec_read(s, &proj_tmp.cur, &sec_tmp_dl))
        return;
    project_apply(&proj_tmp.cur, &sec_tmp_dl);
    ui.force = 0;                                      /* (project_apply asks for a black fill: a scene loaded redraws in place, no flash) */
    ui.redraw = 1;
    live_sec = (int8_t)s;
}
/* the Optimist UI's SONG screen and SAVE layer (ui/optimist): section / scene s cleared, stopped: its record, its FX
 * record and extras gone (the arena's dropped, the log's written empty); a scene's patterns stay (other scenes may
 * play them). -> 0 done, else said */
static int sec_scene_clear(uint32_t s)
{
    static const uint8_t ID0[] = {
#if FELUCCA_AUTO
        SX_ID0,
#endif
        FXR_ID0, DLR_ID0, 0};                          /* (its extras, FX and LFO records, then its own: the log's order) */
    uint32_t i;
    int rc = 0;
    s %= SEC_IDS;
    sec_pend_drop(s);
#if FELUCCA_AUTO
    sec_pend_del(SEC_IDS + s);
#endif
    for (i = 0; !rc && i < sizeof ID0; i++)
        if (slg_has(ID0[i] + s)) {
            if (song.playing || transport_req)         /* (playing: the record reads as none now, its tombstone is written when quiet) */
                (void)slg_clear_pending(ID0[i] + s), sec_dirty |= 0x8000u;
            else
                rc = slg_put(ID0[i] + s, sec_rbuf, 0, 0);
        }
    if (rc) {
        ui_message("SAVE ERROR");
        return 1;
    }
    if (live_sec == (int8_t)s)
        live_sec = -1;
    sec_gen++;
    return 0;
}

/* the Optimist UI's project names (NAME: ui/optimist/op_name.c): one record of the log, id SEC_ID_NAMES, 16 names of
 * 12 bytes (ASCII, 0-padded; all 0: none), slot s's at 12 s. Id 23 is one of the song ids (16..23) that every build
 * since the log's phase 0 reads and keeps through a compaction (sec_log.c), so a firmware without names keeps them;
 * the snapshots carry it with the patterns' ids (snapshots.c SN_LOG0..). A record of another length is not ours: no
 * names. Read once and again when the log's record changed (its sequence number) */
#define SEC_ID_NAMES (FELUCCA_PATTERNS ? 21u : 23u)   /* (format 2: a device-wide id, sec_log.c SEC_ID_PNAMES: the projects' names) */
#define SEC_NAME_LEN 12u
_Static_assert(SEC_ID_NAMES > SEC_ID_PSTATE && SEC_ID_NAMES < SEC_ID_PAT0, "the names: a song id of the log");
static struct {
    uint8_t n[16][SEC_NAME_LEN];
    uint32_t seq;                                      /* the record read (its sequence number + 1; 0: none read) */
} sec_nm;
static void sec_names_get(void)
{
    uint32_t key = slg.at[SEC_ID_NAMES] ? slg.aseq[SEC_ID_NAMES] + 1u : 1u;
    if (sec_nm.seq == key)
        return;
    sec_nm.seq = key;
    if (slg.alen[SEC_ID_NAMES] != sizeof sec_nm.n || slg_get(SEC_ID_NAMES, &sec_nm.n[0][0]) != (int)sizeof sec_nm.n)
        memset(sec_nm.n, 0, sizeof sec_nm.n);
}
static void sec_name(uint32_t s, char *b)             /* project slot s's name -> b (13 bytes), "" none */
{
    uint32_t i;
    sec_names_get();
    for (i = 0; i < SEC_NAME_LEN && sec_nm.n[s % 16u][i]; i++)
        b[i] = (char)sec_nm.n[s % 16u][i];
    b[i] = 0;
}
static int sec_name_set(uint32_t s, const char *nm)   /* stopped: slot s named nm ("": none) -> 0 written */
{
    uint8_t v[SEC_NAME_LEN] = {0};
    uint32_t i;
    for (i = 0; i < SEC_NAME_LEN && nm[i]; i++)
        v[i] = (uint8_t)nm[i];
    sec_names_get();
    if (!memcmp(sec_nm.n[s % 16u], v, sizeof v))
        return 0;                                      /* (the same: nothing to write) */
    memcpy(sec_nm.n[s % 16u], v, sizeof v);
    sec_nm.seq = 0;                                    /* (read again after the write) */
    return slg_put(SEC_ID_NAMES, &sec_nm.n[0][0], sizeof sec_nm.n, 0) != 0;
}

/* the bars a section's loop takes: its longest pattern, ceil(LEN x step / bar), 1..64 (SLOOP 2.4 section_bars); a part
 * whose BARS says AUTO lasts this long, the shorter patterns looping until the scene's end (arrangement_apply) */
static uint32_t project_bars(const project_t *p)
{
    uint32_t k, bars = 1;
    for (k = 0; k < NTRK; k++) {
        uint32_t len = (uint32_t)clamp(p->t[k].p[P_SLEN], 1, NSTEP), u = div_units((uint32_t)p->t[k].p[P_SDIV] % NDIV_STEP);
        uint32_t b = (len * u + 4u * BEAT_U - 1u) / (4u * BEAT_U);   /* (64 x 8 beats fits 32 bits) */
        if (b > bars)
            bars = b;
    }
    return bars > 64u ? 64u : bars;
}
static uint32_t section_bars(uint32_t s)
{
    project_t *p = &proj_tmp.cur;                      /* (the main loop's scratch, as section_load) */
    return sec_read(s % SEC_IDS, p, &sec_tmp_dl) ? project_bars(p) : 1u;
}
/* a live jump (song layer while playing): staged now, applied by the audio ISR on the next bar; 0 = empty */
static int section_cue(uint32_t s)
{
    s %= SEC_IDS;
    sec_stage_id = -1;                                 /* (the ISR leaves the stage alone while it is written) */
    if (!sec_read(s, &sec_stage_p, &sec_stage_d))
        return 0;
    sec_stage_gen = sec_gen;
    sec_stage_id = (int8_t)s;
    live_req = (int8_t)s;
    return 1;
}

/* the arena's record i into the log as id (none: the log's cleared): 0 ok, slg_put's result */
static int sec_pend_log(uint32_t id, uint32_t i)
{
    return slg_put(id, sec_pend.data + sec_pend.off[i], sec_pend.len[i], 1);
}
static void sections_write(void)                       /* the pending sections and the song into flash */
{
    uint32_t i;
#if FELUCCA_LIVE_SAVE
    uint32_t one = 0;                                  /* (playing: one pattern or section a call, LIVE_ONE) */
#define LIVE_DONE() (one && LIVE_ONE())
#else
#define LIVE_DONE() 0
#endif
#if FELUCCA_PATTERNS
    for (i = SEC_PEND_PAT; flash_ok && i < SEC_PEND_FX && !LIVE_DONE(); i++)  /* the patterns first: a scene names them */
        if (sec_pend_has(i) && !sec_pend_log(SEC_ID_PAT0 + i - SEC_PEND_PAT, i)) {
            sec_pend_del(i);                           /* (the FX records past them go with their sections, below) */
#if FELUCCA_LIVE_SAVE
            one = 1;
#endif
        }
    for (i = 0; flash_ok && i < 64u && !LIVE_DONE(); i++)    /* then the live patterns (stamped by the saved ones now in) */
        if (sec_pend_has(SEC_PEND_LV + i) && !sec_pend_has(SEC_PEND_PAT + i)) {
            int rc = pat_live_log(i);
            if (!rc) {
#if FELUCCA_LIVE_SAVE
                one = 1;
#endif
            } else if (rc == 1) {
                pat_live_full = 1;                     /* (the log full: it waits in RAM, said; the song never waits) */
            }
        }
#endif
    if (flash_ok)
        for (i = 0; i < SEC_IDS && !LIVE_DONE(); i++)
            if (sec_pend_has(i)) {
                int rc = sec_pend_log(i, i);
#if FELUCCA_AUTO
                if (!rc)                               /* (its extras: the arena's, none: an older record cleared) */
                    rc = sec_pend_log(SX_ID0 + i, SEC_IDS + i);
                if (!rc)
                    sec_pend_del(SEC_IDS + i);
#endif
                if (!rc)                               /* (its FX record: the arena's, none: an older one cleared) */
                    rc = sec_pend_log(FXR_ID0 + i, SEC_PEND_FX + i);
                if (!rc)                               /* (its LFO record: the same) */
                    rc = sec_pend_log(DLR_ID0 + i, SEC_PEND_DL + i);
                if (!rc) {
                    sec_pend_drop(i);
#if FELUCCA_LIVE_SAVE
                    one = 1;                           /* (a failed one keeps none of the others waiting) */
#endif
                } else if (rc == 1) {                  /* (the log filled meanwhile: kept in RAM, said once) */
                    ui_message("MEM FULL");
                    continue;
                }
            }
    if (flash_ok && !LIVE_DONE() && slg_tombs_write())
        ui_message("SAVE ERROR");                      /* (kept pending: tried again) */
    sec_dirty = 0;
    for (i = 0; i < SEC_IDS; i++)
        sec_dirty |= (uint16_t)((uint32_t)sec_pend_has(i) << i);
    if (slg_tombs_any())
        sec_dirty |= 0x8000u;                          /* (a clear still waits) */
#if FELUCCA_PATTERNS
    for (i = SEC_PEND_PAT; i < SEC_PEND_FX; i++)
        if (sec_pend_has(i) || sec_pend_has(SEC_PEND_LV + i - SEC_PEND_PAT))
            sec_dirty |= 0x8000u;                      /* (a pattern still waits: written with the sections; a live one too) */
    if (pat_live_full)
        pat_full_say();
#endif
    if (song_dirty && !LIVE_DONE()) {
        song_dirty = 0;
#if FELUCCA_PATTERNS && FELUCCA_ARRANGER
        (void)sec_song_put_all(&arrangement);          /* (format 2: the project's chain and BARS are the log's) */
        (void)sec_sbars_put();
#endif
        settings_save();
    }
#undef LIVE_DONE
}

/* ---- the audio ISR's side (arranger_scene.c) */
static uint32_t arrangement_ready(void) { return sec_ready(); }
static void arrangement_apply(uint32_t scene)
{
    uint32_t k;
    if (sec_stage_id != (int8_t)scene) {               /* (not staged in time: the section playing goes on) */
        sec_misses++;
        return;
    }
    arrangement_clock.pat_bars = (uint8_t)project_bars(&sec_stage_p);   /* (a part that says A: the scene's longest pattern) */
    arrangement_clock.auto_bars = scene_bars[scene % 16u] ? scene_bars[scene % 16u] : arrangement_clock.pat_bars;   /* (a part that says S: the scene's BARS, AUTO its longest pattern) */
    for (k = 0; k < NTRK; k++) {
        track_t *t = &trk[k];
        seq_release(t);
        trk_all_off(t);
        t->nheld = t->arp_phys = t->arp_note = t->rh_n = t->rskip_n = 0;
        t->rskip_lanes = 0;
    }
#if FELUCCA_PATTERNS
    {   /* a track the scene keeps (or whose slot it names again): what it plays; a track leaving its slot: exchanged with the
         * stage (issue 142: its outgoing pattern kept there for the main loop, pat_left_service), its steps and lists left
         * alone by proj_apply (pat_apply_keep) */
        uint32_t sw = pat_scene_apply(0), j, i;
        int16_t v[NTRK][4];
        for (k = 0; k < NTRK; k++)
            if ((sw >> k) & 1u) {
                pat_left_s[k] = pat_cur[k];
                pat_swap_isr(k, 0);
                for (i = 0; i < 4u; i++)
                    v[k][i] = trk[k].p[P_SLEN + i];
            }
        pat_apply_keep = (uint8_t)sw;
        proj_apply(&sec_stage_p, &sec_stage_d, 0);
        pat_apply_keep = 0;
        for (j = 0; j < NTRK; j++)
            if ((sw >> j) & 1u)
                for (i = 0; i < 4u; i++)
                    trk[j].p[P_SLEN + i] = v[j][i];
        pat_left |= (uint8_t)sw;
        pat_scene_apply(1);                            /* (the launches the stage held: played now) */
    }
#else
    proj_apply(&sec_stage_p, &sec_stage_d, 0);
#endif
    sec_stage_id = -1;                                 /* (used: the main loop stages the next) */
    sync_reload = 1;
    ui.redraw = 1;                                     /* (a scene launched: every band again in place, no black fill of the LCD: that flashed the whole screen) */
}

/* main loop: keep the stage holding the section the ISR will want next: stopped in song mode the song's first
 * part, playing a song its next part (a live jump is staged by section_cue) */
static void sec_service(void)
{
    int want = -1;
#if FELUCCA_PATTERNS
    pat_left_service();                                /* the patterns the ISR left in the stage: kept (issue 142) */
    pat_service();                                     /* the launched patterns into the stage (pat.c) */
#endif
#if FELUCCA_QCHAIN
    uint32_t cn = chain_n;                              /* (once: the audio ISR's STOP may clear it meanwhile) */
    if (cn && song.playing && !arrangement_clock.running)   /* a quick chain: its next entry */
        want = chain_sec[((chain_i + 1u) % cn) % CHAIN_MAX];
#endif
    if (arrangement_enabled && arrangement.count) {
        if (!song.playing && !transport_req)
            want = arrangement.entry[0].scene;
        else if (arrangement_clock.running) {
            uint32_t nx = arrangement_clock.index + 1u;
            if (nx >= arrangement.count)
                nx = arrangement.loop ? 0u : 0xFFu;
            if (nx != 0xFFu)
                want = arrangement.entry[nx].scene;
        }
    }
    if (want < 0 || live_req >= 0 || (sec_stage_id == (int8_t)want && sec_stage_gen == sec_gen))
        return;
    if (song.playing && arrangement_clock.running && arrangement_clock.bar + 1u >= arr_eff_bars(&arrangement.entry[arrangement_clock.index], &arrangement_clock) &&
        sec_stage_id >= 0)
        return;                                        /* (the bar the stage is due: leave it) */
    sec_stage_id = -1;
    if (sec_read((uint32_t)want, &sec_stage_p, &sec_stage_d)) {
        sec_stage_gen = sec_gen;
        sec_stage_id = (int8_t)want;
    }
}

/* ---- the first start with the log: the four old project slots (FUN*, A/B objects) become sections A..D */
static __attribute__((noinline)) int sec_old_any(void)   /* old objects still in the area? */
{
    uint32_t s, any = 0;
    for (s = 0; s < SEC_LOG_SECTORS; s++) {
        st_hdr_t h;
        any |= SEC_OLD(s, h);                          /* (another firmware's, kept: not an old slot of ours) */
    }
    return any != 0;
}
static void sec_migrate(void)
{
    uint32_t i, s;
    if (!sec_old_any())
        return;
    for (i = 0; i < 4u; i++) {
        st_hdr_t h;
        int cur = st_current(OBJ_PROJECT0 + i, &h);    /* the current copy (0 A, 1 B), < 0 none */
        if (cur >= 0 && !slg_has(i) && proj_get(OBJ_PROJECT0 + i, &proj_tmp.cur, &sec_tmp_dl)) {
            uint32_t n, stale = 2u * i + (cur ? 0u : 1u);
#if FELUCCA_MOTION
            motion_flash_read(OBJ_PROJECT0 + i, &proj_tmp.cur);   /* (its motion, beside it: into the record) */
#endif
            n = sec_encode_mig(&proj_tmp.cur, &sec_tmp_dl, sec_rbuf);   /* (the motion in its chunk) */
            if (!slg.sorder[stale] || slg.head != stale) {
                if (slg_open(stale))
                    return;                            /* (flash: tried again at the next start) */
            }
            if (SEC_ALIGN(SEC_HEAD + n) > slg_free_in_head() || slg_append_raw(i, slg.seq++, sec_rbuf, n))
                return;
        }
        if (cur >= 0) {                                /* its current copy: in the log now */
            uint32_t c = 2u * i + (uint32_t)cur;
#if FELUCCA_SL24_SAFE
            if (SLG_KEPT(c))
                continue;                              /* (not ours: never erased; its stale copy may go) */
#endif
            if (c != slg.head && !st_erase(slg_off(c)))
                slg.sorder[c] = 0;
        }
    }
    for (s = 0; s < SEC_LOG_SECTORS; s++) {            /* what is left of the old objects */
        st_hdr_t h;
        if (s != slg.head && SEC_OLD(s, h) && !st_erase(slg_off(s)))
            slg.sorder[s] = 0;
    }
}
#if FELUCCA_PATTERNS || FELUCCA_AUTO
/* PATTERNS builds before 2026-10-08 wrote the FX record of a scene stored while playing as a pattern, at log id
 * SEC_ID_STRAY0 + s (= SEC_PEND_FX's offset past the patterns: the step extras' 88..103), and none at FXR_ID0 + s. A
 * scene has no extras of its own (pat_scene_put clears them), so a record there beside scene s is dead, or that FX
 * record (keyed by the scene's record): moved to its id when s has none, then cleared (the extras' readers never
 * see it). Started again if cut. */
#define SEC_ID_STRAY0 (SEC_ID_PAT0 + NTRK * PAT_N)
static void sec_fx_rescue(void)
{
    uint32_t s, key;
    int g;
    for (s = 0; s < SEC_ID_SONG; s++) {
        if (!slg_has(SEC_ID_STRAY0 + s) || slg.alen[SEC_ID_STRAY0 + s] > sizeof fxr_rbuf || (g = slg_get(s, sec_rbuf)) <= 0 ||
            !(sec_rbuf[0] & SEC_SCN))
            continue;
        key = proj_hash(sec_rbuf, (uint32_t)g);
        g = slg_get(SEC_ID_STRAY0 + s, fxr_rbuf);
        if (g >= (int)(4u + FXR_HEAD) && !memcmp(fxr_rbuf, &key, 4) && fxr_rbuf[4] == FXR_VER && !slg_has(FXR_ID0 + s) &&
            slg_put(FXR_ID0 + s, fxr_rbuf, (uint32_t)g, 0))
            continue;                                  /* (not moved: kept for the next start) */
        (void)slg_put(SEC_ID_STRAY0 + s, fxr_rbuf, 0, 0);
    }
}
#endif
#if FELUCCA_PATTERNS
static int proj_copy(void);
#endif
static void sec_boot(void)                             /* persist_boot */
{
    uint32_t s;
    if (!sec_pend_ok())
        sec_pend_clear();
    if (!flash_ok)
        return;
    {                                                  /* (old objects are not erased here) */
        if (sec_old_any()) {                           /* scan what the log has, migrate, then the log as usual */
            memset(&slg, 0, sizeof slg);
            slg.seq = slg.sseq = 1;
            for (s = 0; s < SEC_LOG_SECTORS; s++)
                slg_scan(s);
            slg.head = SEC_LOG_SECTORS;
            for (s = 0; s < SEC_LOG_SECTORS; s++)
                if (slg.sorder[s] && (slg.head >= SEC_LOG_SECTORS || slg.sorder[s] > slg.sorder[slg.head]))
                    slg.head = s;
            if (slg.head < SEC_LOG_SECTORS)
                slg.fill = slg_scan(slg.head);
            sec_migrate();
            if (sec_old_any()) {                       /* (cut short: the log stays shut, read only, until the next */
                slg.up = 0;                            /* start goes on; nothing may erase what still waits) */
                return;
            }
        }
    }
    slg_boot();
#if FELUCCA_PATTERNS || FELUCCA_AUTO
    if (slg.up)
        sec_fx_rescue();                               /* (a scene's FX record a build before the fix misfiled) */
#endif
#if FELUCCA_PATTERNS
    if (slg.up) {
        pat_migrate();                                 /* (the old sections become scenes: once, resumed if cut) */
        (void)proj_copy();                             /* (a save as cut short: finished, project_save_as) */
    }
#endif
    for (s = 0; s < SEC_IDS; s++)                      /* (a warm reset: what still waits for flash) */
        if (sec_pend_has(s))
            sec_dirty |= (uint16_t)(1u << s);
}
#if FELUCCA_PATTERNS
/* ---- projects (docs/PROJECTS-DESIGN.md): the log's records are the open project's (sec_log.c format 2, slg_open_proj).
 * A project holds its state (SEC_ID_STATE: a plain section record, the steps in it; its extras, FX and LFO records at
 * SX_ID_STATE / FXR_ID_STATE / DLR_ID_STATE), its scenes A..P, its patterns, its song chain (SEC_ID_SONG, whole), the
 * scenes' BARS and the tracks' sources (SEC_ID_PSTATE). The project names are device-wide (SEC_ID_NAMES 21). Which
 * project is open is the settings record's (project.c persist_t open_proj), never the log's: opening one needs no room */
#define SEC_ID_STATE 19u
_Static_assert(SEC_ID_STATE > SEC_ID_SONG && SEC_ID_STATE < SEC_ID_NAMES && SEC_ID_STATE != SEC_ID_PSTATE, "the state: a song id of the log");
static uint8_t open_proj;                              /* the open project, 0..15 (PROJ_HID: a recall, in no slot) */
#define PROJ_OK(p) ((p) < PROJ_SLOTS || (FELUCCA_PROJ_PC && (p) == PROJ_HID))
static void persist_flush_now(void);                   /* project.c */
/* what the open project keeps beside its scenes and patterns, read for the scope just opened (the stage and the live
 * section forgotten: they were another project's) */
static void proj_scope_read(void)
{
    sec_gen++;
    sec_stage_id = -1;
    live_sec = -1;
    memset(pat_cur, PAT_NONE, NTRK);
    pat_state_load();
#if FELUCCA_ARRANGER
    (void)sec_song_get_all(&arrangement);
    sec_sbars_get();
#endif
    if (flash_ok && slg.up && !song.playing && !transport_req) {
        uint8_t skip[SLG_LV_N];                        /* (a saved pattern still in the arena: its live one is judged once it is in) */
        uint32_t j;
        for (j = 0; j < SLG_LV_N; j++)
            skip[j] = (uint8_t)sec_pend_has(SEC_PEND_PAT + j);
        slg_live_sweep(skip);                          /* (the live patterns made from a saved record since replaced: dropped) */
    }
}
/* stopped, p a project: the arena into the log. Something left in it (the log full: a live pattern, a scene stored while
 * playing) refuses the switch, said (-2): it would be lost (before 2026-11-01 the arena was cleared all the same) */
static int proj_quiet(uint32_t p)
{
    uint32_t i, lv = 0, any = 0;
    if (!PROJ_OK(p) || !flash_ok)
        return -1;
    persist_flush_now();
    for (i = 0; i < SEC_PEND_N; i++)
        if (sec_pend_has(i) && (i < SEC_IDS || i >= SEC_PEND_PAT))   /* (a section's step extras go with it) */
            any = 1, lv |= i >= SEC_PEND_LV;
    if (any || slg_tombs_any()) {
        ui_message(lv ? "MEM FULL: SAVE OR RELOAD" : "MEM FULL");
        return -2;
    }
    sec_pend_clear();
    sec_dirty = 0;
    return 0;
}
/* project p opened for the log (stopped): what waits in the arena is written first (the song and the autosave with it),
 * then the index is p's. The work stays as it is (project_open loads p's state into it; at boot the autosave is the
 * work). 0 ok, -1 flash */
static int project_scope_set(uint32_t p)
{
    int rc = proj_quiet(p);
    if (rc)
        return rc;
    if (slg_open_proj(p))
        return -1;
    open_proj = (uint8_t)p;
    proj_scope_read();
    return 0;
}
/* the work as the open project's state (PROJECT page SAVE; stopped): 0 ok, 1 MEM FULL, -1 flash */
static int state_save(void)
{
    uint32_t n, key;
    int rc;
    if (!flash_ok)
        return -1;
    n = sec_capture();
    key = proj_hash(sec_rbuf, n);
    rc = slg_put(SEC_ID_STATE, sec_rbuf, n, 0);
#if FELUCCA_AUTO
    if (!rc)
        rc = sx_log_put(SX_ID_STATE, key, &proj_tmp.cur, 0);
#endif
    if (!rc)
        rc = fxr_log_put(FXR_ID_STATE, key, &proj_tmp.cur, 0);
    if (!rc)
        rc = dlr_log_put(DLR_ID_STATE, key, &proj_tmp.cur, 0);
    if (!rc) {
        pat_state_save();                              /* (the tracks' sources, as the autosave keeps them) */
        sec_gen++;
    }
    return rc;
}
/* PROJECT page SAVE into slot s (stopped; issue 142, the user 2026-11-01: SAVE saves everything, Elektron's way): the tracks'
 * edits kept as live patterns, then (another slot: a save as, the patterns as they play copied) every live pattern of the open
 * project its saved one, then the work as its state. RELOAD goes back to this. 0 ok, 1 MEM FULL, -1 flash, -2 refused (said) */
static int project_save_as(uint32_t t);
static int project_save_all(uint32_t s)
{
    int rc = pat_leave_all();
    if (!rc && s != open_proj)
        rc = project_save_as(s);
    if (!rc)
        rc = pat_promote_all();
    if (!rc)
        rc = state_save();
    return rc;
}
/* the open project's state into the work: 1 loaded, 0 none (the work left as it is) */
static int state_load(void)
{
    int n = flash_ok ? slg_get(SEC_ID_STATE, sec_rbuf) : 0;
    uint32_t key;
    if (n <= 0 || !sec_decode(sec_rbuf, (uint32_t)n, &proj_tmp.cur, &sec_tmp_dl))
        return 0;
    key = proj_hash(sec_rbuf, (uint32_t)n);
#if FELUCCA_AUTO
    sx_log_get(SX_ID_STATE, key, &proj_tmp.cur);
#endif
    fxr_log_get(FXR_ID_STATE, key, &proj_tmp.cur);
    dlr_log_get(DLR_ID_STATE, key, &proj_tmp.cur);
    memset(pat_bref[0], PAT_NONE, NTRK);               /* (the record names no pattern: the sources are the project's) */
    project_apply(&proj_tmp.cur, &sec_tmp_dl);
    pat_state_load();
    return 1;
}
/* PROJECT page LOAD: project p opened, its state into the work: 1 loaded, 0 opened with no state (the caller blanks the
 * work), -1 flash, -2 refused (said: MEM FULL). The tracks' edits are kept first as the open project's live patterns
 * (issue 142: they stay that project's, played again when it opens) */
static int project_open(uint32_t p)
{
    int rc = pat_leave_all();
    if (rc)
        return rc < 0 ? rc : -2;
    rc = project_scope_set(p);
    if (rc)
        return rc;
    return state_load();
}
static int proj_tomb(uint32_t p)                       /* project p opened, every record of its cleared: 0 ok, -1 not all */
{
    uint32_t i;
    int rc = 0;
    if (slg_open_proj(p))
        return -1;
    for (i = 0; i < SLG_IX; i++)                       /* (a clear not written: the others still tried; the live patterns too) */
        if (!SLG_DEV(i) && slg_has(i) && slg_put(i, sec_rbuf, 0, 0))
            rc = -1;
#if SLG_V2
    if (slg_unk_clear(p))                              /* (a later firmware's ids: MIDI tracks' phase 0) */
        rc = -1;
#endif
    if (!rc && p == PROJ_HID)
        slg_hid = 0;
    else if (!rc)
        slg.pused &= (uint16_t)~(1u << (p & 15u));
    return rc;
}
/* PROJECT page DELETE (any project) and NEW (the open one): every record of project p gone (its state, scenes, patterns,
 * song, sources) and its name; stopped. The open project stays open. 0 ok, -1 a record not cleared (the next clear tries again) */
static int project_clear(uint32_t p)
{
    uint32_t was = open_proj;
    int rc = proj_quiet(p);
    if (rc)
        return rc;
    rc = proj_tomb(p);
    if (slg_open_proj(was))
        return -1;
    if (p == was)
        proj_scope_read();
    if (!rc && p < 16u && sec_name_set(p, ""))                    /* its name too (2026-10-24: a cleared project kept its name) */
        rc = -1;
    return rc;
}
/* a save as, by its marker (SEC_ID_SAVEAS: from, to): every record of project "to" cleared (as DELETE: its old records
 * marked dead by their tombstones, never copied again by a compaction), then every record of "from" copied into "to",
 * then the marker cleared. Run again from the start by the next boot when cut (sec_boot): "to" cleared again (the
 * copies made so far too) and copied whole, so "to" reads as its old self (the marker not done) or as the whole copy
 * (the boot finishes it before anything opens it), never a mix. 0 ok (-1 no marker), else not finished (the marker
 * kept: the next boot) */
static int proj_copy(void)
{
    uint32_t i, f, t;
    int n;
    if (slg_get(SEC_ID_SAVEAS, sec_rbuf) != 2)
        return -1;
    f = sec_rbuf[0], t = sec_rbuf[1];
    if (proj_tomb(t) || slg_open_proj(f))
        return -1;
    for (i = 0; i < SLG_IDS; i++) {                    /* (slg_make_room moves records, never sec_rbuf's bytes) */
        uint32_t o = 0;
        if (SLG_DEV(i))
            continue;
        if (SLG_LV_ID(i) && slg_live_ok(i))            /* a pattern as it plays: its live record (issue 142: a save as saves */
            n = slg_get(SLG_LVX(i), sec_rbuf), o = 4;  /*  everything, the target holds no live pattern) */
        else
            n = slg_get(i, sec_rbuf);
        if (n > 0 && (uint32_t)n <= o)
            continue;                                  /* (live: the slot played empty) */
        if (n != 0 && (n < 0 || slg_make_room(SEC_ALIGN(SEC_HEAD + (uint32_t)n - o), SLG_IDS) ||
                       slg_append_rawp(i, t, slg.seq++, sec_rbuf + o, (uint32_t)n - o)))
            return -1;
    }
#if SLG_V2
    if (slg_unk_copy(f, t))                            /* (a later firmware's ids too: "copy everything") */
        return -1;
#endif
    return slg_put(SEC_ID_SAVEAS, sec_rbuf, 0, 1);
}
/* PROJECT page SAVE into another slot t (the user, 2026-10-25: a save as, "copy everything"): the open project's records
 * (its state as saved, scenes, patterns, song, BARS, sources) copied over whatever t held, t the open project (the
 * caller saves the work as its state). The room for the whole copy and the reserve checked first: 1 MEM FULL, nothing
 * written, t as it was; stopped. -1 flash (cut short: the project the index holds is the open one, the next boot
 * finishes the copy) */
static int project_save_as(uint32_t t)
{
    uint8_t m[2];
    uint32_t i;
    slg_model_t sm;
    i = (uint32_t)proj_quiet(t);                       /* (the arena into the open project first: it is copied too) */
    if (i)
        return (int)i;
    sm_init(&sm);                                      /* (t's old records counted as live, though its clears drop them; */
    for (i = 0; i < SLG_IDS; i++)                      /* an id without a record counted as a clear) */
        if (!sm_put(&sm, SLG_IDS, slg.alen[i]))
            return 1;
#if SLG_V2
    {
        slg_unk_t u;                                   /* (a later firmware's records: t's cleared, the open one's copied) */
        slg_unk_scan(t, &u);
        for (i = 0; i < SLG_NUNK; i++)
            if (u.at[i] && u.len[i] && !sm_put(&sm, SLG_IDS, 0))
                return 1;
        slg_unk_scan(open_proj, &u);
        for (i = 0; i < SLG_NUNK; i++)
            if (u.at[i] && u.len[i] && !sm_put(&sm, SLG_IDS, u.len[i]))
                return 1;
    }
#endif
    if (!sm_keep(&sm))
        return 1;
    m[0] = open_proj, m[1] = (uint8_t)t;
    if (slg_put(SEC_ID_SAVEAS, m, 2, 1))
        return -1;
    i = (uint32_t)proj_copy();                         /* (not finished: the open project stays) */
    return project_scope_set(i ? open_proj : t) | (int)i;
}
/* project p holds something (a live record of its: a state, a scene, a pattern, a chain): the PROJECT page's strip */
static int project_slot_used(uint32_t p) { return p < PROJ_SLOTS && ((slg.pused >> p) & 1u); }
static uint32_t project_cur(void) { return open_proj; }   /* the open project (the UI) */
#if FELUCCA_PROJ_PC
/* stopped, a project of a slot open: the recall it replaced (loaded over, or saved into this slot) gives its room back. The
 * settings first: a power cut never starts on a project emptied here */
static void proj_hid_drop(void)
{
    if (open_proj == PROJ_HID || !slg_hid || !flash_ok || !slg.up)
        return;
    settings_save();
    (void)proj_tomb(PROJ_HID);                         /* (not all: the next one tries again) */
    (void)slg_open_proj(open_proj);
}
#endif
#endif
static void proj_slots_drop(void)                      /* a restore done: nothing in RAM goes back to flash */
{
    sec_pend_clear();
    sec_dirty = 0;
    song_dirty = 0;
}

#if FELUCCA_BENCH == 4
/* the emulator's measure of the stage (bench.c scenario 4): what plays now encoded once, decoded n times;
 * -> the record's length + the decodes that worked */
static uint32_t sec_bench(uint32_t n)
{
    uint32_t len = sec_capture(), ok = 0, i;
    for (i = 0; i < n; i++)
        ok += (uint32_t)sec_decode(sec_rbuf, len, &sec_stage_p, &sec_stage_d);
    return len + ok;
}
#endif
#if FELUCCA_SL24_SAFE
#include "../sl24/sl24_guard.c"          /* SLOOP 2.4's projects, autosave, FM6 bank, samples kept (never erased), shown as 2.4's */
#endif
