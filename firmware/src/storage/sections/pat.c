/* SPDX-License-Identifier: GPL-3.0-only */
/* Per-track patterns and scenes (docs/PATTERNS-DESIGN.md), included by sections.c. Each track has 16 pattern slots,
 * each a record of the section log (sec_log.c id PAT_ID(track, slot): 24..87); a scene is a section record with
 * SEC_SCN (sec_codec.c): the sound and the mix without the steps, and each track's pattern.
 *
 *   pattern record  flags (PF_*), LEN DIV SWING GATE (a byte each), [PF_MOT: n, n x (place, param, value): the
 *                   track's automation], the step bitmap and steps up to LEN (sec_codec.c's form, codec A or B: PF_B,
 *                   the shorter), [PF_SX: the track's SLOOP 2.4 step extras, stepx.h's stored form]
 *                   The version (PF_VER): V2 (phase 3) for a track with automation: the chunk is the automation
 *                   store's list (seq/auto.h: up to 128 events, place's bit 6 STEP-ONLY), no PF_SX; V1 without (no
 *                   chunk). An older Optimist's V1 records with a motion chunk (at most 64 hold events) and PF_SX's
 *                   2.4 extras are still read, never written. A build before V2 refuses a V2 record (its
 *                   version): the pattern reads as missing there (counted, said), never as something it is not
 *
 * Every build with the log reads them: a scene is flattened as it is read (pat_flatten: sec_read puts its patterns
 * into the project), so a build without FELUCCA_PATTERNS plays a scene as the section it would be, and stores a
 * section over it as before (its patterns stay in the log). FELUCCA_PATTERNS stores scenes: each track's working
 * copy remembers the slot it came from (pat_cur); storing scene s refers to that slot when the copy is unchanged
 * (shared, nothing written), else writes it (into its source when no other scene uses it, else slot s or the
 * lowest free one: copy-on-write), the patterns first, the scene last (the commit). Old sections become scenes at
 * the first start (pat_migrate), one at a time, cut anywhere: the next start goes on (a section not converted
 * still plays as it is). */
#define PAT_ID(k, s) (SEC_ID_PAT0 + PAT_N * (k) + (s))
#define SEC_ID_PSTATE 17u                              /* the working copies' sources (pat_cur), with the autosave */
_Static_assert(PAT_ID(NTRK - 1u, PAT_N - 1u) < 88u && PAT_N == SLG_MPAT_N, "the patterns' log ids: 24..87 (the MIDI tracks' 142..205, sec_log.c)");
enum { PF_MOT = 1, PF_B = 2, PF_DRUM = 4, PF_ON = 8, PF_SX = 16, PF_V1 = 0x20, PF_V2 = 0x40, PF_VER = 0xE0 };
static uint32_t pat_missing;                           /* patterns a scene named and the log did not have */

/* pattern (k, s)'s saved record -> buf (SEC_REC_MAX), its length; 0 none */
static uint32_t pat_get_saved(uint32_t k, uint32_t s, uint8_t *buf)
{
    return sec_fetch(FELUCCA_PATTERNS ? SEC_PEND_PAT + PAT_N * k + s : SEC_PEND_N, PAT_ID(k, s), buf, SEC_REC_MAX);
}
#if FELUCCA_PATTERNS
/* ---- the live patterns (issue 142, docs/PATTERNS-DESIGN.md 9): each pattern keeps its edits not saved as a live record
 * (sec_log.c: the id again under the tag 0x10 | p), its base stamp first (the saved record's sequence number it was made
 * from). One that stands is what the pattern plays (a launch, a scene, the song); the saved one is what RELOAD goes back to.
 * Written when the edited pattern is left (a launch, a stop, a scene, the song's next part, another project), into the
 * arena (SEC_PEND_LV) and, stopped, into the log at once; playing, by sections_write (LIVE_SAVE) */
#define PAT_LIX(k, s) SLG_LVX(PAT_ID(k, s))
static uint32_t pat_pend(uint32_t k, uint32_t s) { return SEC_PEND_PAT + PAT_N * k + s; }
static uint32_t pat_lpend(uint32_t k, uint32_t s) { return SEC_PEND_LV + PAT_N * k + s; }
static uint8_t pat_live_full;                          /* a live pattern waits in RAM: the log was full (pat_full_say) */
static int pat_leave(const project_t *p, uint32_t k);
static void persist_flush_now(void);                   /* (project.c) */
static int proj_tmp_busy(void);
static int pat_store_slot(uint32_t k, uint32_t s);
static int pat_write(uint32_t k, uint32_t s, uint32_t n);
/* where (k, s)'s live pattern stands: 1 the arena (newer than anything in the log), 2 the log (made from the saved
 * record there now, which does not wait in the arena), 0 none */
static int pat_live_at(uint32_t k, uint32_t s)
{
    if (k >= NTRK || s >= PAT_N)
        return 0;
    if (sec_pend_has(pat_lpend(k, s)))
        return 1;
    return flash_ok && !sec_pend_has(pat_pend(k, s)) && slg_live_ok(PAT_ID(k, s)) ? 2 : 0;
}
/* its bytes (the stamp left out) -> buf, their length (0: the pattern plays empty, or none: pat_live_at) */
static uint32_t pat_get_live(uint32_t k, uint32_t s, uint8_t *buf)
{
    uint32_t i = pat_lpend(k, s), n;
    int w = pat_live_at(k, s);
    if (w == 1) {
        n = sec_pend.len[i] > 4u ? sec_pend.len[i] - 4u : 0u;
        memcpy(buf, sec_pend.data + sec_pend.off[i] + 4, n);
        return n;
    }
    if (w == 2 && (n = slg.alen[PAT_LIX(k, s)]) > 4u && !st_read(slg_at(PAT_LIX(k, s)) + SEC_HEAD + 4u, buf, n - 4u))
        return n - 4u;
    return 0;
}
/* pattern (k, s) as it plays (its live pattern, else its saved one) -> buf, its length; 0 none */
static uint32_t pat_get(uint32_t k, uint32_t s, uint8_t *buf)
{
    return pat_live_at(k, s) ? pat_get_live(k, s, buf) : pat_get_saved(k, s, buf);
}
/* the live pattern dropped (the arena's, the log's: a tombstone, playing a pending clear) */
static void pat_live_drop(uint32_t k, uint32_t s)
{
    sec_gen++;                                         /* (the grid's marks, a staged scene: read again) */
    sec_pend_del(pat_lpend(k, s));
    if (slg_has(PAT_LIX(k, s))) {
        if (song.playing || transport_req || !flash_ok)
            (void)slg_clear_pending(PAT_LIX(k, s)), sec_dirty |= 0x8000u;
        else
            (void)slg_put(PAT_LIX(k, s), sec_rbuf, 0, 1);
    }
}
/* "T2 5", "DR 16" -> b, its length (5 at most, no 0 written) */
static uint32_t pat_name_of(char *b, uint32_t k, uint32_t s)
{
    uint32_t n = 3;
    b[0] = IS_DRUMK(k) ? 'D' : 'T';
    b[1] = IS_DRUMK(k) ? 'R' : (char)('1' + k);
    b[2] = ' ';
    if (s >= 9u)
        b[n++] = (char)('0' + (s + 1u) / 10u);
    b[n++] = (char)('0' + (s + 1u) % 10u);
    return n;
}
static void pat_full_say(void)                         /* a live pattern waits in RAM (the log full): said, once a write */
{
    pat_live_full = 0;
    ui_message("MEM FULL: SAVE OR RELOAD");
}
/* the arena's live pattern i (16 x track + slot) into the log, its base stamp now (the saved record in the log: sections_write
 * writes the saved ones first). Never the reserve. 0 written, 1 MEM FULL (it waits), -1 flash */
static int pat_live_log(uint32_t i)
{
    uint32_t pi = SEC_PEND_LV + i, b = slg_base_of(SEC_ID_PAT0 + i);
    int rc;
    memcpy(sec_pend.data + sec_pend.off[pi], &b, 4);
    sec_pend_seal();
    rc = slg_put(SLG_LV0 + i, sec_pend.data + sec_pend.off[pi], sec_pend.len[pi], 0);
    if (!rc)
        sec_pend_del(pi);
    return rc;
}
/* the live pattern (k, s) := n bytes at sec_rbuf + 4: into the arena, stopped into the log at once. 0 kept (in the log, or
 * waiting in RAM: MEM FULL said), 3 lost (the RAM full too: named) */
static int pat_live_put(uint32_t k, uint32_t s, uint32_t n)
{
    static char msg[] = "T1 16 EDITS LOST";
    uint32_t z = 0;
    memcpy(sec_rbuf, &z, 4);
    if (sec_pend_put(pat_lpend(k, s), sec_rbuf, n + 4u)) {
        memcpy(msg + pat_name_of(msg, k, s), " EDITS LOST", 12);
        ui_message(msg);
        return 3;
    }
    if (slg_has(PAT_LIX(k, s)))
        slg.tomb[PAT_LIX(k, s) >> 5] &= ~(1u << (PAT_LIX(k, s) & 31u));   /* (a clear pending: this record replaces it) */
    sec_gen++;                                         /* (a staged scene naming the slot: read again, it plays this) */
    if (song.playing || transport_req || !flash_ok || sec_pend_has(pat_pend(k, s))) {
        sec_dirty |= 0x8000u;                          /* (sections_write, when the log may be written) */
        return 0;
    }
    if (pat_live_log(PAT_N * k + s) == 1) {
        sec_dirty |= 0x8000u;
        pat_full_say();
    }
    return 0;
}
#else
#define pat_get pat_get_saved
#endif

/* a pattern record (n bytes) of track k -> t's steps and its LEN DIV SWING GATE, its automation into l (0: none) and
 * its PLAY bit into *on; 0 not a pattern this build reads (l then empty). A V1 record's motion chunk holds hold events
 * (step 0..63) and its PF_SX chunk the step extras (stepx.h: added as step-only events); a V2 record's chunk is the
 * list (auto.h: n up to 128, place with STEP-ONLY), and it has no PF_SX */
static int pat_decode(const uint8_t *a, uint32_t n, uint32_t k, proj_trk_t *t, auto_list_t *l, uint8_t *on)
{
    const uint8_t *e = a + n, *ev = 0;
    uint32_t f, i, c = 0, v;
#if FELUCCA_AUTO
    auto_list_t sl;
    stepx_t sx;
    if (!l)
        l = &sl;
    l->n = 0;
#endif
    if (n < 5u || !(f = a[0], v = f & PF_VER, v == PF_V1 || (v == PF_V2 && !(f & PF_SX))) ||
        !(f & PF_DRUM) != (!IS_DRUMK(k)))
        return 0;
    for (i = 0; i < 4u; i++)
        t->p[P_SLEN + i] = a[1u + i];
    a += 5;
    if (f & PF_MOT) {
        if (a >= e || (c = *a) > (v == PF_V1 ? 64u : AUTO_MAX) || (uint32_t)(e - a) < 1u + 3u * c)
            return 0;
        ev = a, a += 1u + 3u * c;
    }
    if (!sec_steps_get(t, k, &a, e, (f & PF_B) != 0))
        return 0;
#if FELUCCA_AUTO
    if (f & PF_SX ? !stepx_decode_trk(&sx, &a, e) : (stepx_clear(&sx), 0))
        return 0;
#else
    if (f & PF_SX)
        a = e;                                         /* (the extras come last: this build plays none) */
#endif
    if (a != e)
        return 0;
#if FELUCCA_AUTO
    if (ev && v == PF_V2 && !auto_dec_trk(l, &ev, ev + 1u + 3u * c))
        return 0;
    for (i = 0; ev && v == PF_V1 && i < c; i++)      /* (V1: hold events; a step past 63 read as its step) */
        (void)auto_put(l, ev[1u + 3u * i] & AUTO_STEP, ev[2u + 3u * i], (int8_t)ev[3u + 3u * i]);
    (void)auto_from_stepx(l, &sx);
    if (on)
        *on = (uint8_t)((f & PF_ON) != 0);
#else
    (void)l, (void)on, (void)ev;
#endif
    return 1;
}

/* a scene read into p (its record's last 4 bytes: refs): each track's pattern put in (none: no steps; keep: what
 * the track plays; missing: no steps, counted), its automation into p's store; the sum again */
static void pat_flatten(project_t *p, const uint8_t *refs)
{
    uint8_t r[NTRK];
    uint32_t k, n;
#if FELUCCA_AUTO
    auto_store_t *ms = auto_fresh(p);
#endif
    memcpy(r, refs, NTRK);                             /* (refs may sit in sec_rbuf: read over below) */
    for (k = 0; k < NTRK; k++) {
        proj_trk_t *t = &p->t[k];
        auto_list_t *l = 0;
        uint8_t on = 0;
#if FELUCCA_AUTO
        l = ms ? &ms->l[k] : 0;
#endif
        if (r[k] == PAT_KEEP) {                        /* (the stage's ISR leaves the track alone: phase 2) */
            uint32_t i;
            steps_store(t->step, &trk[k], k);
            for (i = 0; i < 4u; i++)
                t->p[P_SLEN + i] = trk[k].p[P_SLEN + i];
            continue;
        }
        if (r[k] < PAT_N && (n = pat_get(k, r[k], sec_rbuf)) != 0 && pat_decode(sec_rbuf, n, k, t, l, &on)) {
#if FELUCCA_AUTO
            if (ms)
                ms->on |= (uint8_t)(on << k);
#endif
            continue;
        }
        pat_missing += r[k] < PAT_N;
        for (n = 0; n < NSTEP; n++)
            sec_step_clear(&t->step[n], k);
        if (l)
            l->n = 0;
    }
    p->sum = proj_sum(p);
#if FELUCCA_AUTO
    if (ms)
        ms->psum = p->sum;
#endif
}

#if FELUCCA_PATTERNS
/* ---- the working copies: each track's source (a slot, PAT_NONE), and those of the project buffers a section
 * passes through (proj_capture writes pat_cur into a buffer's, proj_apply takes it back; a scene read sets its
 * references) */
static uint8_t pat_bref[3][NTRK];                      /* proj_tmp, the stage, the song's backup of the loop */
#ifndef PROJ_TMP_AT
#define PROJ_TMP_AT (&proj_tmp.cur)                    /* (a host test's own proj_tmp) */
#endif
static uint8_t *pat_refs_of(const project_t *p)
{
    if (p == PROJ_TMP_AT)                              /* (an address: the audio's apply asks too) */
        return pat_bref[0];
    if (p == &sec_stage_p)
        return pat_bref[1];
#if FELUCCA_ARRANGER && !defined(PROJ_HOST)
    if (p == &song_keep)
        return pat_bref[2];
#endif
    return 0;
}
/* proj_capture (apply 0) / proj_apply (1) of buffer p: its sources follow the tracks (another buffer: none) */
static void pat_mark(const project_t *p, int apply)
{
    uint8_t *r = pat_refs_of(p);
    uint32_t k;
    for (k = 0; k < NTRK; k++)
        if (!apply) {
            if (r)
                r[k] = pat_cur[k];
        } else if (!r || r[k] != PAT_KEEP)
            pat_cur[k] = r ? r[k] : PAT_NONE;
}

/* the record of track k of project p -> out (SEC_REC_MAX room), its length; 0: an empty pattern (no step, motion
 * or extras: the scene says none). V2 when it has automation (a list or a PLAY bit), else V1 (no chunk: the same bytes) */
static uint32_t pat_encode_m(const project_t *p, const void *mv, uint32_t k, uint8_t *out)
{
    const proj_trk_t *t = &p->t[k];
    uint8_t *o = out + 5;
    uint32_t i, f = PF_V1 | (IS_DRUMK(k) ? PF_DRUM : 0u), b = !sec_test_a && sec_b_gain(t, k) > 0;
#if FELUCCA_AUTO
    const auto_store_t *m = (const auto_store_t *)mv;
    const auto_list_t *l = m ? &m->l[k] : 0;
    if (l && l->n) {                                   /* V2: the list (V1's motion chunk and 2.4 extras: read only) */
        f = (f & ~(uint32_t)PF_VER) | PF_V2 | PF_MOT;
        o += auto_enc_trk(l, o);
    }
    if (m && ((m->on >> k) & 1u))
        f = (f & ~(uint32_t)PF_VER) | PF_V2 | PF_ON;
#endif
    for (i = 0; i < 4u; i++)
        out[1u + i] = (uint8_t)t->p[P_SLEN + i];
    {
        uint8_t *s = o, any = 0;
        o = sec_steps_put(t, k, o, (int)b, 0);
        for (i = 0; i < (sec_len(t) + 7u) / 8u; i++)
            any |= s[i];                               /* (the bitmap: a step kept) */
        f |= (b ? PF_B : 0u) | (any ? 0u : 0x100u);
    }
    if ((f & 0x100u) && !(f & (PF_MOT | PF_ON | PF_SX)))
        return 0;
    out[0] = (uint8_t)f;
    (void)mv;
    return (uint32_t)(o - out);
}
#if FELUCCA_AUTO
#define pat_encode(p, k, out) pat_encode_m(p, auto_of(p), k, out)
#else
#define pat_encode(p, k, out) pat_encode_m(p, 0, k, out)
#endif

/* ---- where patterns are, who uses them */
/* a pattern there (saved, or a live one with steps) */
static int pat_has_saved(uint32_t k, uint32_t s) { return sec_pend_has(pat_pend(k, s)) || slg_has(PAT_ID(k, s)); }
static int pat_has(uint32_t k, uint32_t s)
{
    int w = pat_live_at(k, s);
    if (w == 1)
        return sec_pend.len[pat_lpend(k, s)] > 4u;
    return w == 2 ? slg.alen[PAT_LIX(k, s)] > 4u : pat_has_saved(k, s);
}
/* the preview of the stored pattern (k, s) without loading it (the patterns screen, ui/optimist/op_laydraw.c): its LEN and,
 * per lane (a synth track: lane 0), which of the first 16 steps are on (a bit each) and their dynamics (2 bits each, LV_*;
 * a synth step's strongest note). Read only (the record is parsed, nothing decoded into a track, nothing written);
 * 0: nothing readable there */
static int pat_peek(uint32_t k, uint32_t s, pat_peek_t *o)
{
    static const uint8_t RK[4] = {2, 0, 1, 3};         /* (LV_NORM, GHOST, SOFT, HARD: their order of strength) */
    const uint8_t *a = sec_rbuf, *e, *m;
    uint32_t n, f, v, len, i, l, c;
    uint8_t st[10];
    uint16_t fo[DRUM_LANES] = {0};                       /* (FILL ONLY: a step a bit, per lane; a synth track's lane 0) */
    memset(o, 0, sizeof *o);
    if (k >= NTRK || s >= PAT_N || (n = pat_get(k, s, sec_rbuf)) < 5u)
        return 0;
    e = a + n, f = a[0], v = f & PF_VER;
    if (!(v == PF_V1 || (v == PF_V2 && !(f & PF_SX))) || !(f & PF_DRUM) != !IS_DRUMK(k))
        return 0;
    len = a[1] < 1u ? 1u : a[1] > NSTEP ? (uint32_t)NSTEP : a[1];
    a += 5;
    if (f & PF_MOT) {
        if (a >= e || (uint32_t)(e - a) < 1u + 3u * (c = *a))
            return 0;
#if FELUCCA_AUTO
        for (i = 0; i < c; i++) {                       /* (the muted notes: AUTO_MUTE / AUTO_SMUTE, this step only, set) */
            uint32_t pl = a[1u + 3u * i], pr = a[2u + 3u * i];
            uint32_t pv = a[3u + 3u * i], b = 1u << (pl & AUTO_STEP);
            if ((pl & AUTO_ONLY) && pv && (pl & AUTO_STEP) < 16u) {
                if (IS_DRUMK(k) && pr >= AUTO_MUTE0 && pr < AUTO_MUTE0 + DRUM_LANES) {
                    if (pv == 1u)                       /* (the lane's one state a hit: muted; FILL ONLY: not shown, it plays in a fill only; NO FILL: as any) */
                        o->mut[pr - AUTO_MUTE0] |= (uint16_t)b;
                    else if (pv == AUTO_LF_FILL)
                        fo[pr - AUTO_MUTE0] |= (uint16_t)b;
                } else if (!IS_DRUMK(k) && pr == AUTO_SMUTE) {
                    o->mut[0] |= (uint16_t)b;
                } else if (!IS_DRUMK(k) && pr == AUTO_FILL && pv == FC_FILL) {
                    fo[0] |= (uint16_t)b;
                }
            }
        }
#endif
        a += 1u + 3u * c;
    }
    m = a;
    if ((uint32_t)(e - m) < (len + 7u) / 8u)
        return 0;
    a += (len + 7u) / 8u;
    for (i = 0; i < len && i < 16u; i++) {
        if (!((m[i >> 3] >> (i & 7u)) & 1u))
            continue;
        if (f & PF_B) {
            if (!sec_unstep_b(&a, e, st))
                return 0;
        } else {
            if ((uint32_t)(e - a) < 10u)
                return 0;
            memcpy(st, a, 10), a += 10;
        }
        if (IS_DRUMK(k)) {
            uint32_t mask = ((uint32_t)st[0] | (uint32_t)st[1] << 8) & DRUM_LMASK;
            for (l = 0; l < DRUM_LANES; l++)
                if (((mask >> l) & 1u) && !((fo[l] >> i) & 1u)) {
                    o->hit[l] |= (uint16_t)(1u << i);
                    o->lvl[l] |= (uint32_t)((st[2u + (l >> 2)] >> ((l & 3u) * 2u)) & 3u) << (2u * i);
                }
        } else if (st[5] == ST_NOTE && st[4] && !((fo[0] >> i) & 1u)) {
            uint32_t best = 0, j;
            for (j = 0; j < st[4] && j < 4u; j++) {
                uint32_t lv = (st[8] >> (2u * j)) & 3u;
                if (j == 0u || RK[lv] > RK[best])
                    best = lv;
            }
            o->hit[0] |= (uint16_t)(1u << i);
            o->lvl[0] |= best << (2u * i);
        }
    }
    o->len = (uint8_t)len;
    return 1;
}
/* scene i's patterns -> r (NTRK); 1 it is a scene (the arena's record, else the log's) */
static int pat_scene_refs(uint32_t i, uint8_t *r)
{
    uint8_t f;
    if (i < SEC_IDS && sec_pend_has(i)) {
        const uint8_t *a = sec_pend.data + sec_pend.off[i];
        if (!(a[0] & SEC_SCN))
            return 0;
        memcpy(r, a + sec_pend.len[i] - NTRK, NTRK);
        return 1;
    }
    return flash_ok && slg_has(i) && !st_read(slg_at(i) + SEC_HEAD, &f, 1) && (f & SEC_SCN) &&
           !st_read(slg_at(i) + SEC_HEAD + slg.alen[i] - NTRK, r, NTRK);
}
/* the scenes but scene `but` that play pattern (k, s): a mask (the log's 16 ids: an 8-section build keeps I..P) */
static uint32_t pat_users(uint32_t k, uint32_t s, uint32_t but)
{
    uint32_t i, m = 0;
    uint8_t r[NTRK];
    for (i = 0; i < SEC_ID_SONG; i++)
        if (i != but && pat_scene_refs(i, r) && r[k] == s)
            m |= 1u << i;
    return m;
}
/* the log's bytes at off (n) are r's? */
static int pat_flash_same(uint32_t off, const uint8_t *r, uint32_t n)
{
    uint32_t o, c;
    uint8_t b[32];
    for (o = 0; o < n; o += c)
        if (c = n - o < sizeof b ? n - o : (uint32_t)sizeof b, st_read(off + o, b, c) || memcmp(b, r + o, c))
            return 0;
    return 1;
}
/* (k, s)'s live pattern stands and holds r (n bytes)? */
static int pat_live_same(uint32_t k, uint32_t s, const uint8_t *r, uint32_t n)
{
    uint32_t i = pat_lpend(k, s);
    int w = pat_live_at(k, s);
    if (w == 1)
        return sec_pend.len[i] == n + 4u && !memcmp(sec_pend.data + sec_pend.off[i] + 4, r, n);
    return w == 2 && slg.alen[PAT_LIX(k, s)] == n + 4u && pat_flash_same(slg_at(PAT_LIX(k, s)) + SEC_HEAD + 4u, r, n);
}
/* pattern (k, s)'s saved record is r (n bytes)? */
static int pat_same(uint32_t k, uint32_t s, const uint8_t *r, uint32_t n)
{
    uint32_t i = pat_pend(k, s), id = PAT_ID(k, s), o, c;
    uint8_t b[32];
    if (sec_pend_has(i))
        return sec_pend.len[i] == n && !memcmp(sec_pend.data + sec_pend.off[i], r, n);
    if (!slg_has(id) || slg.alen[id] != n)
        return 0;
    (void)o, (void)c, (void)b;
    return pat_flash_same(slg_at(id) + SEC_HEAD, r, n);
}
/* the slot a changed pattern of track k (from slot src) goes to when scene s is stored: its source when no other
 * scene plays it, else slot s, else the lowest; a slot qualifies when no other scene plays it and it is empty, the
 * source, or scene s's own. PAT_NONE: none (NO FREE PATTERN) */
static uint32_t pat_slot(uint32_t k, uint32_t src, uint32_t s)
{
    uint32_t j, c;
    for (j = 0; j < PAT_N + 2u; j++)
        if ((c = j == 0 ? src : j == 1 ? s : j - 2u) < PAT_N && !pat_users(k, c, s) &&
            (c == src || !pat_has(k, c) || pat_users(k, c, PAT_ALL)))
            return c;
    return PAT_NONE;
}

/* ---- storing */
static int sec_room_ids(const uint32_t *ids, const uint32_t *lens, uint32_t cnt, int playing);
static int sec_read(uint32_t s, project_t *p, dlrec_t *d);
static uint32_t sec_capture(void);
static uint32_t pat_scene_enc(const project_t *p, const dlrec_t *d, const uint8_t *ref, uint8_t *out)
{
    uint32_t n = sec_body(p, d, out, 1);
    out[0] |= SEC_SCN;
    memcpy(out + n, ref, NTRK);
    return n + NTRK;
}
/* record r (n bytes) as log id: into the arena (playing), else the log (0 ok) */
static int pat_put(uint32_t id, uint32_t pi, const uint8_t *r, uint32_t n, int arena)
{
    int rc = arena ? sec_pend_put(pi, r, n) ? 3 : 0 : slg_put(id, r, n, 1);
    if (!rc && !arena)
        sec_pend_del(pi);                              /* (an older one waiting in the arena: gone) */
    if (!rc && SLG_LV_ID(id))
        pat_live_drop((id - SEC_ID_PAT0) / PAT_N, (id - SEC_ID_PAT0) % PAT_N);   /* (a pattern saved: its edits are the saved
                                                        * record now, no live one; issue 142) */
    return rc;
}
/* project p (in proj_tmp.cur: its drum record d, its tracks' sources src) stored as scene s: the changed patterns
 * written first (the slot each goes to: pat_slot), the scene last; arena: into the pending arena (playing), else
 * the log; playing: s is the playing scene (it may use the reserve). src gets the slots the scene names. -> 0 ok,
 * 1 MEM FULL, 3 the arena is full, 0x10 | track: no free pattern on that track, -1 flash (nothing is written but
 * on a flash error) */
static int pat_scene_put(uint32_t s, const project_t *p, const dlrec_t *d, uint8_t *src, int arena, int playing)
{
    uint8_t ref[NTRK], w = 0;
    uint32_t k, c, n, ids[NTRK + 1u], lens[NTRK + 1u], cnt = 0, used = sec_pend.used;
    int rc;
    _Static_assert(NTRK == 4u, "a scene names 4 patterns");
    for (k = 0; k < NTRK; k++) {
        ref[k] = PAT_NONE;
        if ((n = pat_encode(p, k, sec_rbuf)) == 0)
            continue;
        if ((c = src[k]) < PAT_N && pat_same(k, c, sec_rbuf, n)) {
            ref[k] = (uint8_t)c;                       /* (unchanged: shared, nothing written) */
            continue;
        }
        if ((c = pat_slot(k, c, s)) >= PAT_N)
            return 0x10 | (int)k;
        ref[k] = (uint8_t)c, w |= (uint8_t)(1u << k);
        ids[cnt] = PAT_ID(k, c), lens[cnt++] = n;
        used += n - (sec_pend_has(pat_pend(k, c)) ? sec_pend.len[pat_pend(k, c)] : 0u);
    }
    ids[cnt] = s, lens[cnt] = n = pat_scene_enc(p, d, ref, sec_rbuf);
    used += n - (sec_pend_has(s) ? sec_pend.len[s] : 0u);
    if (!sec_room_ids(ids, lens, cnt + 1u, playing))
        return 1;
    if (arena && used > SEC_ARENA)
        return 3;
    for (k = 0; k < NTRK; k++)
        if (((w >> k) & 1u) && (rc = pat_put(PAT_ID(k, ref[k]), pat_pend(k, ref[k]), sec_rbuf, pat_encode(p, k, sec_rbuf), arena)) != 0)
            return rc;
    if ((rc = pat_put(s, s, sec_rbuf, pat_scene_enc(p, d, ref, sec_rbuf), arena)) != 0)
        return rc;
#if FELUCCA_AUTO
    sec_pend_del(SEC_IDS + s);                         /* (its extras are the patterns' now: an older record cleared) */
    if (!arena && slg_has(SX_ID0 + s))
        (void)slg_put(SX_ID0 + s, sec_rbuf, 0, 1);
#endif
    if (arena)                                         /* its FX record beside it, keyed by the scene record (in sec_rbuf) */
        rc = fxr_pend(s, lens[cnt]);
    else {
        sec_pend_del(SEC_PEND_FX + s);
        rc = fxr_log_put(FXR_ID0 + s, proj_hash(sec_rbuf, lens[cnt]), p, playing);
    }
    if (!rc && arena)                                  /* its drum lane LFO record the same (dlfo_rec_log.c) */
        rc = dlr_pend(s, lens[cnt]);
    else if (!rc) {
        sec_pend_del(SEC_PEND_DL + s);
        rc = dlr_log_put(DLR_ID0 + s, proj_hash(sec_rbuf, lens[cnt]), p, playing);
    }
    if (rc)
        return rc;
    memcpy(src, ref, NTRK);
    for (n = k = 0; k <= cnt; k++)
        n += lens[k];                                  /* (the gauge: stores of this size, the new patterns with it; a store */
    if (w || n > sec_last_n)                           /*  that shares them all does not lower it) */
        sec_last_n = n;
    sec_gen++;
    return 0;
}
/* the working copy (sec_capture: proj_tmp.cur) stored as scene s (pat_scene_put); the tracks' sources follow. Says
 * what went wrong; -> 0 stored */
static int pat_store(uint32_t s, int arena, int playing)
{
    static char msg[] = "T1: NO FREE PATTERN";
    int rc = pat_scene_put(s, &proj_tmp.cur, &sec_tmp_dl, pat_bref[0], arena, playing);
    if (!rc)
        memcpy(pat_cur, pat_bref[0], NTRK);
    else if (rc & 0x10) {
        msg[0] = IS_DRUMK((rc & 15)) ? 'D' : 'T';
        msg[1] = IS_DRUMK((rc & 15)) ? 'R' : (char)('1' + (rc & 15));
        ui_message(msg);
    } else
        ui_message(rc == 1 ? "MEM FULL" : rc == 3 ? "STOP TO SAVE MORE" : "SAVE ERROR");
    return rc;
}

/* ---- the first start of a PATTERNS build: each old section becomes a scene (its tracks' patterns into slot s
 * when it is free, else the lowest; then the scene: the commit). Cut anywhere: what is not converted plays as it
 * is and is converted at the next start; a slot a cut conversion wrote is taken again (its source) */
static void pat_migrate(void)
{
    uint32_t s;
    uint8_t f, src[NTRK];
    for (s = 0; s < SEC_IDS; s++) {
        if (sec_pend_has(s) || !slg_has(s) || st_read(slg_at(s) + SEC_HEAD, &f, 1) || (f & SEC_SCN) ||
            !sec_read(s, &proj_tmp.cur, &sec_tmp_dl))
            continue;
        memset(src, (int)s, NTRK);
        if (pat_scene_put(s, &proj_tmp.cur, &sec_tmp_dl, src, 0, 0))
            return;                                    /* (MEM FULL or flash: the rest stay sections) */
    }
}

/* the sources of the working copies with the autosave (id SEC_ID_PSTATE: 4 bytes; none: every track's none) */
static int pat_state_get(uint8_t *b) { return slg.alen[SEC_ID_PSTATE] == NTRK && slg_get(SEC_ID_PSTATE, b) == (int)NTRK; }
static int pat_has(uint32_t k, uint32_t s);
static uint32_t pat_users(uint32_t k, uint32_t s, uint32_t but);
static void pat_state_save(void)
{
    uint8_t b[NTRK];
    if (!pat_state_get(b) || memcmp(b, pat_cur, NTRK))
        (void)slg_put(SEC_ID_PSTATE, pat_cur, NTRK, 1);
}
/* issue 142 (jsmonzani, 2026-10-31: "one could consider from the very beginning that we are on pattern 1 ... no 'working in
 * memory without being in a pattern' anymore"): a track with no source is on pattern 1 when that slot holds nothing and no
 * scene names it, so its edits are pattern 1's from the start (a scene stored, a launch away: kept there). A project whose
 * track has no source and pattern 1 in use keeps it as it was: never another pattern's edits */
static void pat_home(void)
{
    uint32_t k;
    for (k = 0; k < NTRK; k++)
        if (pat_cur[k] == PAT_NONE && !pat_has(k, 0) && !pat_users(k, 0, PAT_ALL))
            pat_cur[k] = 0;
}
static void pat_state_load(void)
{
    uint8_t b[NTRK];
    uint32_t k;
    if (pat_state_get(b))
        for (k = 0; k < NTRK; k++)
            pat_cur[k] = b[k] < PAT_N ? b[k] : PAT_NONE;
    pat_home();
}

/* ---- launching a pattern on a track (docs/PATTERNS-DESIGN.md section 3). The main loop decodes it into the stage
 * (sec_stage_p.t[k], its motion and extras into the stage's stores: pat_service), the audio ISR switches the track
 * at its moment (pat_switch, from seq_tick): at the end of the pattern playing (PW_END), on the next bar (PW_BAR)
 * or on the next step, where the pattern is (PW_NOW). A scene staged meanwhile takes the track's pattern with it
 * ("scene C with drums 5"); a song part re-read after a switch (the launch lasts until the next part) */
#if FELUCCA_AUTO
/* track k's list and PLAY bit in dst := src's (0: none; the others' kept) */
static void auto_put_trk(auto_store_t *d, const auto_store_t *s, uint32_t k)
{
    k %= NTRK;
    if (s)
        d->l[k] = s->l[k];
    else
        d->l[k].n = 0;
    d->on = (uint8_t)((d->on & ~(1u << k)) | (s ? s->on & (1u << k) : 0u));
}
#endif
/* pattern s of track k (PAT_NONE or an empty slot: no step, the track's values) -> p's track k, its automation into
 * p's store (only this track's: the store is emptied first) */
static void pat_load_trk(uint32_t k, uint32_t s, project_t *p)
{
    proj_trk_t *t = &p->t[k];
    uint32_t n, i;
    auto_list_t *l = 0;
    uint8_t on = 0;
#if FELUCCA_AUTO
    auto_store_t *ms = auto_for(p, 1);
    if (ms)
        auto_store_clear(ms), l = &ms->l[k];
#endif
    for (i = 0; i < 4u; i++)
        t->p[P_SLEN + i] = trk[k].p[P_SLEN + i];
    if (s >= PAT_N || (n = pat_get(k, s, sec_rbuf)) == 0 || !pat_decode(sec_rbuf, n, k, t, l, &on)) {
        for (i = 0; i < NSTEP; i++)
            sec_step_clear(&t->step[i], k);
        if (l)
            l->n = 0;
        on = 0;
    }
#if FELUCCA_AUTO
    if (ms)
        ms->on = (uint8_t)(on << k);
#endif
    (void)on;
}
/* p's track k (pat_load_trk) -> the working track k, its automation (the ISR, or the IRQ off) */
static void pat_take(track_t *t, uint32_t k, const project_t *p)
{
    uint32_t i;
    steps_load(t, k, p->t[k].step);
    for (i = 0; i < 4u; i++)
        t->p[P_SLEN + i] = (int16_t)clamp(p->t[k].p[P_SLEN + i], TP[P_SLEN + i].min, TP[P_SLEN + i].max);
#if FELUCCA_MOTION
    motion_restore(t);
#endif
#if FELUCCA_AUTO
    auto_put_trk(&auto_w, auto_for(p, 0), k);
    ngate_apply_trk(k);                                /* (the notes' own ends: into its steps, seq/ngate.h) */
    auto_touch(k);
#endif
}
/* ---- playing (issue 142, phase 2): the outgoing pattern of a switch is kept without a buffer of its own. The audio ISR
 * exchanges the working track k with the stage's track k (pat_swap_isr) instead of copying the stage over it: the incoming
 * pattern plays, the stage holds the outgoing one, and the main loop (pat_left_service, before anything stages again)
 * writes it as its slot's live pattern (pat_leave_rec: into the arena, the log by sections_write: LIVE_SAVE while playing) */
static uint8_t pat_left;                               /* the tracks whose outgoing pattern waits in the stage (the ISR sets) */
static uint8_t pat_left_s[NTRK];                       /* each one's slot */
static uint8_t pat_noleave;                            /* the tracks whose next switch keeps nothing (RELOAD) */
static void pat_swap_isr(uint32_t k, int fold)
{
    track_t *t = &trk[k];
    proj_trk_t *s = &sec_stage_p.t[k];
    uint32_t i;
    pstep_t x;
#if FELUCCA_AUTO
    auto_store_t *m = auto_for(&sec_stage_p, 0);
    if (m) {                                           /* the lists and PLAY bits exchanged (the outgoing's own note ends */
        auto_list_t *a = &auto_w.l[k], *b = &m->l[k];  /*  into its list first, as a capture puts them) */
        uint32_t n, on = auto_w.on;
        (void)ngate_unfold(a, t->step, k);
        n = a->n > b->n ? a->n : b->n;
        for (i = 0; i < n; i++) {
            auto_ev_t e = a->ev[i];
            a->ev[i] = b->ev[i];
            b->ev[i] = e;
        }
        n = a->n, a->n = b->n, b->n = (uint8_t)n;
        auto_w.on = (uint8_t)((auto_w.on & ~(1u << k)) | (m->on & (1u << k)));
        m->on = (uint8_t)((m->on & ~(1u << k)) | (on & (1u << k)));
    }
#endif
    for (i = 0; i < NSTEP; i++) {                      /* the steps, one at a time through one temporary */
        if (IS_DRUMK(k)) {
            memcpy(&x, &t->dstep[i], DSTEP_SN);
            memcpy(&t->dstep[i], &s->step[i], DSTEP_SN);
            t->dstep[i].acc = 0;                       /* (the ACCENT lane: its events fold back, as steps_load) */
        } else {
            memcpy(&x, &t->step[i], STEP_SN);
            memcpy(&t->step[i], &s->step[i], STEP_SN);
            memset(t->step[i].ngate, 0, sizeof t->step[i].ngate);
        }
        memcpy(&s->step[i], &x, sizeof x);
    }                                                  /* (never a memset of t->step here: the drum track's dstep[] is the same
                                                        *  memory, the incoming pattern went with it: issue 234) */
    for (i = 0; i < 4u; i++) {
        int16_t v = s->p[P_SLEN + i];
        s->p[P_SLEN + i] = t->p[P_SLEN + i];
        t->p[P_SLEN + i] = (int16_t)clamp(v, TP[P_SLEN + i].min, TP[P_SLEN + i].max);
    }
#if FELUCCA_MOTION
    motion_restore(t);
#endif
#if FELUCCA_AUTO
    if (fold) {                                        /* (a scene: proj_apply folds every track) */
        ngate_apply_trk(k);
        auto_touch(k);
    }
#endif
    (void)fold;
}
/* launch pattern s (PAT_NONE: none, the track stops) on track k, when (PW_*); stopped: at once. keep: the outgoing
 * pattern's edits kept as its live pattern (issue 142; RELOAD: not) */
static void pat_launch_keep(uint32_t k, uint32_t s, uint32_t when, int keep)
{
    k %= NTRK;
    if (!song.playing && !transport_req) {
        if (proj_tmp_busy())
            return;
        if (keep) {
            (void)sec_capture();
            (void)pat_leave(&proj_tmp.cur, k);
        }
        pat_load_trk(k, s, &proj_tmp.cur);
        fm1_irq_off();
        undo_mark(&trk[k], (undo_sess += 4u) | 3u);
        pat_take(&trk[k], k, &proj_tmp.cur);
        pat_cur[k] = (uint8_t)s;
        pat_req[k] = PAT_NONE;
        pat_staged &= (uint8_t)~(1u << k);
        fm1_irq_on();
        return;
    }
    fm1_irq_off();
    pat_req[k] = (uint8_t)(s < PAT_N ? s : PAT_STOP);
    pat_when[k] = (uint8_t)when;
    pat_bar[k] = clk_beat >> 2;
    pat_staged &= (uint8_t)~(1u << k);                 /* (staged again by pat_service) */
    pat_noleave = (uint8_t)(keep ? pat_noleave & ~(1u << k) : pat_noleave | 1u << k);
    fm1_irq_on();
}
static void pat_launch(uint32_t k, uint32_t s, uint32_t when) { pat_launch_keep(k, s, when, 1); }
/* main loop: each launch waiting, decoded into the stage */
static void pat_service(void)
{
    uint32_t k;
    for (k = 0; k < NTRK; k++)
        if (pat_req[k] != PAT_NONE && !((pat_staged >> k) & 1u) && !proj_tmp_busy()) {
            uint32_t s = pat_req[k];
            pat_load_trk(k, s == PAT_STOP ? PAT_NONE : s, &proj_tmp.cur);
            fm1_irq_off();
            if (pat_req[k] == s) {                     /* (not launched again meanwhile) */
                memcpy(&sec_stage_p.t[k], &proj_tmp.cur.t[k], sizeof sec_stage_p.t[k]);
#if FELUCCA_AUTO
                if (auto_for(&sec_stage_p, 0))
                    auto_put_trk(auto_for(&sec_stage_p, 0), auto_for(&proj_tmp.cur, 0), k);
#endif
                pat_staged |= (uint8_t)(1u << k);
            }
            fm1_irq_on();
        }
}
/* the audio ISR, seq_tick: track t enters grid step abs (len: its LEN); its launched pattern waits in the stage.
 * Its moment: the switch (an undo level of the track, its take ends), -> the LEN it plays now */
static uint32_t pat_switch_isr(track_t *t, uint32_t abs, uint32_t len)
{
    uint32_t k = trk_index(t), w = pat_when[k];
    if (live_req >= 0 || (w == PW_END && trk_idx(t, abs) != trk_top(t)) ||
        (w == PW_BAR && ((clk_beat & 3u) || (clk_beat >> 2) == pat_bar[k])))
        return len;
    FAST_CALL(seqev, undo_mark)(t, (undo_sess += 4u) | 3u);
    if (((pat_noleave >> k) & 1u) || pat_cur[k] >= PAT_N)
        FAST_CALL(seqev, pat_take)(t, k, &sec_stage_p);  /* (RELOAD, or a track from no slot: nothing to keep) */
    else if (pat_req[k] != pat_cur[k]) {
        pat_left_s[k] = pat_cur[k];                    /* (the outgoing kept: the stage holds it now) */
        FAST_CALL(seqev, pat_swap_isr)(k, 1);          /* (XIP: the swap is cold, once a switch; the ISR's RAM code calls it FAR) */
        pat_left |= (uint8_t)(1u << k);
    }                                                  /* (the slot playing launched again: its edits play on, from step 1) */
    pat_noleave &= (uint8_t)~(1u << k);
    trk_loop_drop(t);                                  /* (the new pattern plays whole) */
    if (w != PW_NOW)
        t->org = abs;                                  /* (from its step 1) */
#if FELUCCA_COND
    cond_reset(k);                                     /* (its step conditions from loop 1, as Felucca's section) */
#endif
    song.rec &= (uint8_t)~(1u << k);                   /* (a take does not run on into another pattern) */
    pat_cur[k] = pat_req[k] == PAT_STOP ? PAT_NONE : pat_req[k];
    pat_req[k] = PAT_NONE;
    pat_staged &= (uint8_t)~(1u << k);
    if (sec_stage_id >= 0)
        sec_stage_id = -1;                             /* (the stage's copy of the next part had this track) */
    return trk_len(t);
}
static uint32_t (*pat_switch)(track_t *t, uint32_t abs, uint32_t len) = pat_switch_isr;   /* (seq.c calls it) */
/* the ISR applies a scene (arrangement_apply), before: a track the scene keeps takes what it plays into the stage, as does
 * a track whose incoming slot is the one it plays (issue 142: its edits play on, from step 1); -> the tracks that leave a
 * slot (to be swapped, pat_swap_isr). After (applied 1): the launches the stage held are played now */
static uint32_t pat_scene_apply(int applied)
{
    uint32_t k, sw = 0;
    for (k = 0; k < NTRK; k++) {
        uint32_t in = (pat_staged >> k) & 1u ? (pat_req[k] == PAT_STOP ? PAT_NONE : pat_req[k]) : pat_bref[1][k];
        int nl = (pat_noleave >> k) & 1u;
        if (!applied && in != PAT_KEEP && !nl && pat_cur[k] < PAT_N && in != pat_cur[k])
            sw |= 1u << k;
        if (!applied && (in == PAT_KEEP || (!nl && in < PAT_N && in == pat_cur[k]))) {
            uint32_t i;
            steps_store(sec_stage_p.t[k].step, &trk[k], k);
            for (i = 0; i < 4u; i++)
                sec_stage_p.t[k].p[P_SLEN + i] = trk[k].p[P_SLEN + i];
#if FELUCCA_AUTO
            if (auto_for(&sec_stage_p, 0)) {
                auto_put_trk(auto_for(&sec_stage_p, 0), &auto_w, k);
                ngate_capture_trk(auto_for(&sec_stage_p, 0), k);
            }
#endif
        } else if (applied && ((pat_staged >> k) & 1u)) {
            pat_cur[k] = pat_req[k] == PAT_STOP ? PAT_NONE : pat_req[k];
            pat_req[k] = PAT_NONE;
            pat_noleave &= (uint8_t)~(1u << k);
        }
    }
    if (applied)
        pat_staged = 0;
    return sw;
}

/* ---- leaving a pattern (issue 142): the working copy of track k (encoded from p) goes back to its slot pat_cur[k]: as
 * that slot's live pattern when it differs from what the slot plays, nothing when it is the same, the live one dropped when it
 * is the saved one again. -> 0 kept (or nothing to keep), 3 lost (said) */
static int pat_leave_rec(uint32_t k, uint32_t s, uint32_t n)   /* (the record: n bytes at sec_rbuf + 4) */
{
    if (s >= PAT_N)
        return 0;                                      /* (a track from no slot: nothing to go back to) */
    if (n ? pat_same(k, s, sec_rbuf + 4, n) : !pat_has_saved(k, s)) {
        if (pat_live_at(k, s))
            pat_live_drop(k, s);                       /* (edited back to the saved one) */
        return 0;
    }
    if (pat_live_same(k, s, sec_rbuf + 4, n))
        return 0;                                      /* (as it was left before) */
    return pat_live_put(k, s, n);
}
static int pat_leave(const project_t *p, uint32_t k)
{
    if (pat_cur[k] >= PAT_N)
        return 0;
    return pat_leave_rec(k, pat_cur[k], pat_encode(p, k, sec_rbuf + 4));
}
/* main loop, before anything stages again (sec_service, sec_read of the stage): the outgoing patterns the ISR left in the
 * stage written as their slots' live patterns (playing: into the arena; sections_write takes them to the log) */
static void pat_left_service(void)
{
    uint32_t k, n;
    for (k = 0; k < NTRK; k++)
        if ((pat_left >> k) & 1u) {
#if FELUCCA_AUTO
            n = pat_encode_m(&sec_stage_p, auto_for(&sec_stage_p, 0), k, sec_rbuf + 4);
#else
            n = pat_encode_m(&sec_stage_p, 0, k, sec_rbuf + 4);
#endif
            (void)pat_leave_rec(k, pat_left_s[k], n);
            fm1_irq_off();
            pat_left &= (uint8_t)~(1u << k);
            fm1_irq_on();
        }
}
/* stopped (or the IRQ's capture: sec_capture): every track's edits kept as its live pattern -> 0, 3 one lost (said) */
static int pat_leave_all(void)
{
    uint32_t k;
    int rc = 0;
#if FELUCCA_PROJ_PC
    if (proj_rx)                                       /* (a LOAD, a SAVE while a recall comes in: it ends the recall) */
        proj_rx = 0, proj_tmp_lent = 0;
#endif
    if (proj_tmp_busy())
        return 0;
    (void)sec_capture();
    for (k = 0; k < NTRK; k++)
        rc |= pat_leave(&proj_tmp.cur, k);
    return rc;
}
/* how many live patterns the open project holds (the arena's and the log's that stand) */
static uint32_t pat_live_count(void)
{
    uint32_t k, s, n = 0;
    for (k = 0; k < NTRK; k++)
        for (s = 0; s < PAT_N; s++)
            n += pat_live_at(k, s) != 0;
    return n;
}
/* PROJECT SAVE (stopped, the arena written: proj_quiet): every live pattern of the open project its saved one, then the live
 * one cleared (a cut between: the live one is stale by its stamp, dropped at the next open; the saved one holds the same).
 * 0 ok, 1 MEM FULL, -1 flash */
static int pat_promote_all(void)
{
    uint32_t i, k, s, n;
    int rc;
    persist_flush_now();                               /* (the arena's patterns into the log first) */
    for (i = 0; i < NTRK * PAT_N; i++) {
        k = i / PAT_N, s = i % PAT_N;
        if (!pat_live_at(k, s))
            continue;
        if (sec_pend_has(pat_lpend(k, s)) || sec_pend_has(pat_pend(k, s)))
            return 1;                                  /* (still in RAM: the log full) */
        n = pat_get_live(k, s, sec_rbuf);
        rc = slg_put(PAT_ID(k, s), sec_rbuf, n, 1);    /* (the reserve too: its live record goes right after) */
        if (rc)
            return rc;
        if (slg_put(PAT_LIX(k, s), sec_rbuf, 0, 1))
            return -1;
    }
    sec_gen++;
    return 0;
}
/* RELOAD (HOME + SEQ; issue 142): track k's edits dropped, its slot's saved pattern back in the working copy. Stopped: at
 * once (an undo level); playing: as a launch of the slot at the end of the pattern (pat_launch, nothing kept). -> 0 done,
 * 1 nothing to reload (no slot) */
static void pat_launch_keep(uint32_t k, uint32_t s, uint32_t when, int keep);
static int pat_reload(uint32_t k)
{
    uint32_t s = pat_cur[k % NTRK];
    if (s >= PAT_N)
        return 1;
    pat_live_drop(k, s);
    pat_launch_keep(k, s, PW_END, 0);
    sec_gen++;
    return 0;
}
/* the editor (ed_pat.c, issue 142 decision 4): record (n bytes in sec_rbuf, n > 0) as pattern (k, s)'s live one (the saved
 * one again: the live one dropped); the slot playing on track k takes it (stopped at once, playing at the pattern's end,
 * nothing kept: what plays is replaced, as a RELOAD would). -> 0 done (in the log, or waiting in RAM: MEM FULL said), 3 lost */
static int pat_live_write(uint32_t k, uint32_t s, uint32_t n)
{
    int rc;
    memmove(sec_rbuf + 4, sec_rbuf, n);
    rc = pat_leave_rec(k, s, n);
    if (!rc && pat_cur[k] == s)
        pat_launch_keep(k, s, PW_END, 0);
    else if (!rc && pat_req[k] == s)
        pat_staged &= (uint8_t)~(1u << k);             /* (a launch waiting for it: decoded again) */
    sec_gen++;
    return rc;
}
/* the editor's SAVE of slot (k, s): the slot track k plays: its working copy saved there (SAVE + SEQ); another: its live
 * pattern the saved one. -> 0 done (nothing to save too), 1 MEM FULL, else said */
static int pat_save_slot(uint32_t k, uint32_t s)
{
    uint32_t n;
    int rc;
    if (pat_cur[k] == s)
        return pat_store_slot(k, s);
    if (!pat_live_at(k, s))
        return 0;
    if (song.playing || transport_req || !flash_ok) {
        n = pat_get_live(k, s, sec_rbuf);
        return pat_write(k, s, n);                     /* (playing: the arena; its live record dropped: pat_put) */
    }
    persist_flush_now();
    if (sec_pend_has(pat_lpend(k, s)))
        return 1;                                      /* (still in RAM: the log full) */
    n = pat_get_live(k, s, sec_rbuf);
    rc = slg_put(PAT_ID(k, s), sec_rbuf, n, 1);
    if (!rc)
        pat_live_drop(k, s);
    sec_gen++;
    return rc;
}
/* the editor's RELOAD of slot (k, s): its live pattern dropped; the slot track k plays: RELOAD (pat_reload) */
static int pat_reload_slot(uint32_t k, uint32_t s)
{
    if (pat_cur[k] == s)
        return pat_reload(k);
    pat_live_drop(k, s);
    sec_gen++;
    return 0;
}
/* track k has edits not saved: its working copy is not its slot's saved pattern, or the slot has a live one */
static int pat_unsaved_trk(uint32_t k, uint32_t chg)
{
    return ((chg >> k) & 1u) || (pat_cur[k] < PAT_N && pat_live_at(k, pat_cur[k]));
}

/* ---- the PATTERN layer's operations (ui/sloop/ui_pat.c; the editor's later). Stopped: the log; playing: the
 * arena (written when quiet, as a section stored while playing), a clear a pending tombstone (sec_log.c slg_clear_pending).
 * -> 0 done, else the message said */
static int pat_write(uint32_t k, uint32_t s, uint32_t n)   /* sec_rbuf (n bytes; 0: cleared) -> pattern (k, s) */
{
    uint32_t id = PAT_ID(k, s), lens = n;
    int rc;
    if (n && !sec_room_ids(&id, &lens, 1, 0))
        rc = 1;
    else if (!n && song.playing) {
        sec_pend_del(pat_pend(k, s));                  /* (cleared while playing: a store waiting in the arena goes, the log's record */
        (void)slg_clear_pending(id);                   /*  reads as none now, its tombstone is written when quiet) */
        pat_live_drop(k, s);                           /* (and its live one: a clear clears both) */
        rc = 0;
    } else
        rc = pat_put(id, pat_pend(k, s), sec_rbuf, n, song.playing || !flash_ok);
    if (!rc && !n && pat_cur[k] == s)
        pat_cur[k] = PAT_NONE;                         /* (the working copy's source is gone: it is unsaved, not "missing") */
    if (!rc && song.playing)
        sec_dirty |= 0x8000u;                          /* (sections_write: the patterns first) */
    if (rc)
        ui_message(rc == 1 ? "MEM FULL" : rc == 3 ? "STOP TO SAVE MORE" : rc == 4 ? "STOP FIRST" : "SAVE ERROR");
    sec_gen++;                                         /* (a staged scene naming it: read again) */
    return rc;
}
/* STORE: track k's working copy into slot s (every scene naming s plays it now); it is the track's source then */
static int pat_store_slot(uint32_t k, uint32_t s)
{
    uint32_t n;
    (void)sec_capture();
    n = pat_encode(&proj_tmp.cur, k, sec_rbuf);
    if (pat_write(k, s, n))
        return 1;
    pat_cur[k] = (uint8_t)s;
    return 0;
}
/* COPY pattern (k, a) to (k2, b): the drum track's to the drum track only */
static int pat_copy(uint32_t k, uint32_t a, uint32_t k2, uint32_t b)
{
    uint32_t n;
    if ((IS_DRUMK(k)) != (IS_DRUMK(k2)) || (k == k2 && a == b) || (n = pat_get(k, a, sec_rbuf)) == 0) {
        ui_message("NO COPY");
        return 1;
    }
    return pat_write(k2, b, n);
}
/* the tracks whose working copy differs from its source (the PATTERN layer's "*"): a mask */
static uint32_t pat_changed(void)
{
    uint32_t k, n, m = 0;
    (void)sec_capture();
    for (k = 0; k < NTRK; k++) {
        n = pat_encode(&proj_tmp.cur, k, sec_rbuf);
        if (pat_cur[k] < PAT_N ? (n ? !pat_same(k, pat_cur[k], sec_rbuf, n) : pat_has(k, pat_cur[k])) : n != 0u)   /* (an empty track whose source holds nothing: as stored) */
            m |= 1u << k;
    }
    return m;
}
/* the first slot of track k with no pattern and no scene naming it, PAT_NONE none */
static uint32_t pat_free(uint32_t k)
{
    uint32_t s;
    for (s = 0; s < PAT_N; s++)
        if (!pat_has(k, s) && !pat_users(k, s, PAT_ALL) && pat_cur[k] != s)   /* (the slot the track is on: its, stored or not) */
            return s;
    return PAT_NONE;
}
/* the Optimist UI's SONG screen (ui/optimist/op_song.c): scene s names v (a slot, PAT_KEEP, PAT_NONE) for track k: one
 * byte of its record. Stopped: the record written again with that reference (the arena's or the log's, into the log), its
 * FX and LFO records keyed again (fx_rec_log.c: they pair with the scene by the record's hash). Playing (the user,
 * 2026-10-20: "it should be saving just few bytes"): the same into the pending arena, written when quiet, as a scene
 * stored live; the scene playing goes on as it is and takes the new reference when launched again. -> 0 done, else said */
static int pat_scene_ref_set(uint32_t s, uint32_t k, uint32_t v)
{
    uint32_t n, i, key, k2;
    int arena = song.playing || transport_req || !flash_ok;
    s %= SEC_IDS;
    n = sec_fetch(s, s, sec_rbuf, SEC_REC_MAX);
    if (n <= NTRK || !(sec_rbuf[0] & SEC_SCN) || k >= NTRK)
        return 1;
    key = proj_hash(sec_rbuf, n);
    if (sec_rbuf[n - NTRK + k] == (uint8_t)v)
        return 0;
    sec_rbuf[n - NTRK + k] = (uint8_t)v;
    if (pat_put(s, s, sec_rbuf, n, arena)) {
        ui_message(arena ? "STOP TO SAVE MORE" : "SAVE ERROR");   /* (the RAM arena is full until the next write) */
        return 1;
    }
    k2 = proj_hash(sec_rbuf, n);
    for (i = 0; i < 2u; i++) {                         /* its FX and LFO records (key first) keyed again */
        const xrec_t *x = i ? &XR_DL : &XR_FX;
        uint32_t rl = xrec_sec_get(x, s);
        if (rl > 4u && !memcmp(x->buf, &key, 4)) {
            memcpy(x->buf, &k2, 4);
            if (arena) {
                sec_pend_del(x->pend0 + s);
                (void)sec_pend_put(x->pend0 + s, x->buf, rl);   /* (no room: the default layout, as a record with an old key) */
            } else {
                (void)xrec_sec_put(x, s, x->buf, rl);
            }
        }
    }
    if (arena)
        sec_dirty |= (uint16_t)(1u << s);              /* (written when quiet) */
    sec_gen++;                                         /* (a staged scene: read again) */
    return 0;
}
#endif
