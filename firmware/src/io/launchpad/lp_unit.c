/* SPDX-License-Identifier: GPL-3.0-only */
/* The FM-1 as the Launchpad's unit (FELUCCA_LAUNCHPAD; jank's Launchpad core, third_party/jank, played the Digitone II through its
 * live control; on the FM-1 the app and the synth are one, so its requests are calls here, its news filled in jank's own structs).
 * Main loop only, except the tap (seq/live_tap.h: the notes the sequencer, the arp and the rolls play, from the audio interrupt).
 * Included by launchpad.c after jank's headers.
 *
 * jank's tracks (owner 2026-11-26, "4 + 11"): 0..2 the parts, 3 the drum track as a whole (a note is the lane whose instrument it
 * is, as the FM-1's MIDI input plays it), 4..14 its lanes 0..10 (14 the ACCENT lane: no sound, no mute, no pan; the pads show lanes
 * 0..9, the User's layout of 2026-11-29: jlapp_set_lane_layout in lp_attach): a lane track's
 * notes are its hits whatever their pitch; its steps, mute, solo, pan and VOL (its sound's LEVEL edit, -24..+6 dB) are the lane's;
 * its length and its clips the drum track's. The writes go where the panel's and the web editor's go (an undo level a track for
 * the steps), so the screen and the editor's live sync follow. */
#include "../../seq/live_tap.h"
#if FELUCCA_LAUNCHPAD
#define LU_HELD 16u                              /* notes held from the pads */
#define LU_LANE0 NTRK                            /* jank's track of lane 0 */
#define LU_TRACKS (NTRK + DRUM_SLANES)
#define LU_NONE 255u
#define LU_DB_MIN (-24)
#define LU_DB_MAX 6
_Static_assert(LU_TRACKS <= JLN_TRACKS && LU_TRACKS <= JDL_TRACKS, "jank's core has a track for each of the FM-1's tracks and lanes");
#if FELUCCA_DRUMS
_Static_assert(JLN_PARTS == NPART && JLN_DRUM_TRACK == TRK_DRUM && JLN_LANE0 == LU_LANE0 && JLN_LANES == DRUM_LANES, "jank's parts and lanes layout (jank_lpunit.h) is the FM-1's: 3 parts, the drum track, its 10 lanes");
#endif

static struct {
    struct { uint8_t trk, note, off; } held[LU_HELD];   /* off: to end, the ring had no room yet */
    uint8_t nheld;
    uint32_t dropped;                            /* notes the tap queued and nobody took */
} lu;

static uint32_t lu_trk(uint32_t jt) { return jt < NTRK ? jt : TRK_DRUM; }             /* the FM-1 track of jank's track jt */
static uint32_t lu_lane(uint32_t jt) { return jt >= LU_LANE0 ? jt - LU_LANE0 : LU_NONE; }   /* its lane, LU_NONE: a track */
static uint32_t lu_note_of(uint32_t l) { return l < DRUM_LANES ? LANE_NOTE_OF(l) : 60u; }  /* a lane's MIDI note (the pads' pitch) */
static uint32_t lu_len(uint32_t k)               /* a note's length as the DN2's LEN code (14 = a step): the track's GATE, a hit a step */
{
    uint32_t g = IS_DRUMK(k) ? 8u : (uint32_t)clamp(trk[k].p[P_SGATE], 0, 127) / 16u;
    return (g ? g : 1u) * 2u - 2u;               /* (eighths of a step e: code 2e - 2) */
}
static void lu_mark_same(const track_t *t)       /* the chord acts of a hold join the undo level its step press opened (one level a hold; undo.c: further marks of the same track and session cost nothing) */
{
    undo_mark(t, undo_sess | 3u);
}
static void lu_mark(const track_t *t)            /* an undo level of its own (the User 2026-11-29: Undo steps back one pad gesture): a step press, a clip lengthening; the panel's undo is the same history */
{
    undo_mark(t, (undo_sess += 4u) | 3u);
}

/* ------------------------------------------------------------------ play: jank's track jt, its note (pitch, or a lane's) --- */
enum { LU_ON, LU_OFF };
static int lu_ring(uint32_t op, uint32_t k, uint32_t note, uint32_t vel)   /* 1: queued for the audio interrupt */
{
#ifdef EDN_Q                                     /* (seq/ednote.c was built: its ring) */
    return ednote_push(op == LU_ON ? EDN_OP_ON : EDN_OP_OFF, k, note, vel);
#else
    (void)op, (void)k, (void)note, (void)vel;
    return 0;
#endif
}
static void lu_flush(void)                       /* the offs due go to the ring; one it had no room for stays for the next pass */
{
    uint32_t i, j = 0;
    for (i = 0; i < lu.nheld; i++)
        if (!lu.held[i].off || !lu_ring(LU_OFF, lu.held[i].trk, lu.held[i].note, 0u))
            lu.held[j++] = lu.held[i];
    lu.nheld = (uint8_t)j;
}
static void lu_all_off(void)
{
    uint32_t i;
    for (i = 0; i < lu.nheld; i++)
        lu.held[i].off = 1;
    lu_flush();
}
/* what a press of jank's track jt plays: the FM-1 track and the note (a lane on the drum track); 0 when nothing (no lane has that
 * note, the ACCENT lane). own: the track's own note (a track pad) */
static int lu_target(uint32_t jt, uint32_t note, int own, uint32_t *k, uint32_t *n)
{
    *k = lu_trk(jt);
    if (jt >= LU_TRACKS)
        return 0;
    if (*k != TRK_DRUM)
        *n = own ? 60u : note;
    else
        *n = jt >= LU_LANE0 ? lu_lane(jt) : own ? 0u : lane_of_note(note);
    return *k != TRK_DRUM || *n < DRUM_LANES;
}
static void lu_play(uint32_t jt, uint32_t note, uint32_t vel, int on, int own)   /* vel 0: 100 */
{
    uint32_t k, n, i;
    if (!lu_target(jt, note, own, &k, &n))
        return;
    if (!on) {                                   /* only a note the pads hold: a key the user holds is left alone */
        for (i = 0; i < lu.nheld; i++)
            if (lu.held[i].trk == k && lu.held[i].note == n && !lu.held[i].off) {
                lu.held[i].off = 1;
                lu_flush();
                return;
            }
    } else if (n <= 127u && lu.nheld < LU_HELD && lu_ring(LU_ON, k, n, vel && !own ? vel : 100u)) {
        lu.held[lu.nheld].trk = (uint8_t)k, lu.held[lu.nheld].note = (uint8_t)n, lu.held[lu.nheld++].off = 0;
    }
}

/* ------------------------------------------------------------------ steps --- */
static int lu_page(uint32_t jt, uint32_t page, struct jdl_page *o)   /* a page of 16 steps of jank's track jt; 0 when none */
{
    uint32_t k = lu_trk(jt), lane = lu_lane(jt), len, pages, i, first;
    const track_t *t = &trk[k];
    if (jt >= LU_TRACKS || (lane != LU_NONE && lane >= DRUM_LANES))
        return 0;                                /* (the ACCENT lane's steps: not shown yet) */
    len = trk_len(t);
    pages = (len + JDL_PAGE_STEPS - 1u) / JDL_PAGE_STEPS;
    if (page >= pages)
        return 0;
    o->track = (uint8_t)jt, o->page = (uint8_t)page, o->pages = (uint8_t)pages, o->length = (uint8_t)len;
    o->loop_mask = 0;                            /* (jank's page mask: not used; the loop is in steps) */
    o->loop_len = (uint8_t)trk_loop_range(t, &first);   /* (the track's own loop: the drum track's for its lanes) */
    o->loop_start = o->loop_len ? (uint8_t)first : 0u;
    for (i = 0; i < JDL_PAGE_STEPS; i++) {
        uint32_t x = page * JDL_PAGE_STEPS + i;
        struct jdl_step *s = &o->step[i];
        memset(s, 0, sizeof *s);
        if (x >= NSTEP)
            continue;
        s->len = (uint8_t)lu_len(k);
        if (IS_DRUMK(k)) {
            const dstep_t *d = &t->dstep[x];
            uint32_t m = dstep_mask(d), l = lane;
            if (l == LU_NONE)                    /* (the drum track as a whole: any hit, the lowest lane's note) */
                for (l = 0; l < DRUM_LANES && !(m >> l & 1u); l++)
                    ;
            s->trig = (uint8_t)(l < DRUM_LANES && (m >> l & 1u));
#if FELUCCA_AUTO
            s->muted = (uint8_t)(s->trig && step_muted(t, x, l));   /* (a muted hit: Mute held + the step, the panel's SAVE held on the note) */
#endif
            s->note = (uint8_t)lu_note_of(l);
            s->vel = (uint8_t)(s->trig ? lvl_vel(dstep_lvl(d, l), 100) : 100u);
            for (; m; m &= m - 1u)
                s->notes++;
        } else {
            const step_t *st = &t->step[x];
            s->trig = (uint8_t)(st->time == ST_NOTE && st->n);
#if FELUCCA_AUTO
            s->muted = (uint8_t)(s->trig && step_muted(t, x, 0));   /* (a muted step: its note stays, it does not play) */
#endif
            s->note = (uint8_t)(st->n ? st->note[0] & 127u : 60u);
            s->vel = (uint8_t)(st->vel ? st->vel & 127u : 100u);
            s->notes = st->n;
            if (s->trig) {                       /* the notes of the step, for the held-step view (the Digitone's page has only the main one) */
                s->listed = 1;
                for (uint32_t c = 0; c < st->n && c < JDL_CHORD_NOTES; c++)
                    s->chord[c] = (uint8_t)(st->note[c] & 127u);
            }
        }
    }
    return 1;
}
/* the loop selector (JLAPP_ACT_LOOP, in steps): `n` steps from step `start` of jank's track jt play on a loop (n 0: the whole pattern again). `ext` (when not 0): the track is
 * lengthened to that many steps FIRST (the new steps empty, an undo level; never past NSTEP: the loop is cut to what exists). per_track 0: every track's (the core says so only for a unit
 * with no loop of its own for each track) */
static void lu_loop_one(track_t *t, uint32_t start, uint32_t n, uint32_t ext)
{
    if (ext > trk_len(t) && ext <= NSTEP) {
        lu_mark(t);
        trk_lengthen(t, ext);
    }
    trk_loop_steps(t, start, n);
}
static void lu_loop(uint32_t jt, uint32_t start, uint32_t n, uint32_t ext, uint32_t per_track)
{
    uint32_t k;
    if (jt >= LU_TRACKS)
        return;
    if (per_track)
        lu_loop_one(&trk[lu_trk(jt)], start, n, ext);
    else
        for (k = 0; k < NTRK; k++)
            lu_loop_one(&trk[k], start, n, ext);
}
enum { LU_CLEAR, LU_TRIG, LU_NOTE, LU_ADD, LU_REMOVE };   /* jank's jdl_step_op */
/* a step of jank's track jt: LU_CLEAR (the drum track as a whole: the lane of `note`, every lane when it has none), LU_TRIG (note 60,
 * velocity 100 when the step has none), LU_NOTE (note, vel; vel 0 / 255 keeps the step's, 100 when none).
 * The chord gesture (the User 2026-11-29: hold a step, its notes light on the keys, a key toggles its note; jank_lpstep.h), synth tracks only; `first` (the act's len 1) opens
 * the hold's one undo level, the rest join it:
 * LU_ADD: `note` joins the step's notes (none twice; at most 4, then CHORD FULL; a track that is not POLY keeps one note a step, the panel's rule: NEEDS POLY; a step without a trig is fresh);
 * LU_REMOVE: the note leaves (seq.c step_del: its level, ratchet and own end with it); the last one takes the trig away */
static void lu_chord(track_t *t, uint32_t x, uint32_t op, uint32_t note, uint32_t vel, uint32_t first)
{
    step_t *s = &t->step[x];
    uint32_t k;
    note &= 127u;
    if (IS_DRUMK(t - trk))
        return;                                  /* (a drum hit is no chord: jank's core never asks) */
    if (op == LU_ADD) {
        if (s->time == ST_NOTE && s->n) {
            if (!rec_poly(t)) {
                ui_lpmsg("NEEDS POLY");          /* (a MONO track keeps one note a step: the first key stands) */
                return;
            }
            for (k = 0; k < s->n && k < 4u && s->note[k] != note; k++)
                ;
            if (k < s->n && k < 4u)
                return;                          /* (already in the chord) */
            if (s->n >= 4u) {
                ui_lpmsg("CHORD FULL");
                return;
            }
        }
    } else if (s->time != ST_NOTE || !s->n) {
        return;                                  /* (nothing to remove from) */
    }
    if (first)
        lu_mark(t);                              /* the hold's one undo level, opened by its first act */
    else
        lu_mark_same(t);
    fm1_irq_off();
    if (op == LU_REMOVE) {
        step_del(s, note);                       /* the note, its level, ratchet and own end go */
        if (!s->n) {
            s->time = ST_REST;                   /* the last one: the trig goes (as lu_step's clear) */
#if FELUCCA_AUTO
            (void)step_mute_set(t, x, 0, 0);
#endif
        }
        fm1_irq_on();
        return;
    }
    if (s->time != ST_NOTE || !s->n) {
        s->n = 0;                                /* a fresh step (seq.c step_add) */
        s->flags = 0;
        s->vel = 0;
        s->lvl = 0;
        s->rat = 0;
        for (k = 0; k < 4u; k++)
            s->ngate[k] = 0;
    }
    k = s->n++;
    s->note[k] = (uint8_t)note;
    s->ngate[k] = 0;
    s->lvl = (uint8_t)(s->lvl & ~(3u << (2u * k)));   /* (LV_NORM, no ratchet) */
    s->rat = (uint8_t)(s->rat & ~(3u << (2u * k)));
    s->time = ST_NOTE;
    if (vel && vel <= 127u)
        s->vel = (uint8_t)vel;
    else if (!s->vel)
        s->vel = 100;
    t->seq_active = 1;
    fm1_irq_on();
}
static void lu_step(uint32_t jt, uint32_t x, uint32_t op, uint32_t note, uint32_t vel, uint32_t first)
{
    uint32_t k = lu_trk(jt), l = lu_lane(jt);
    track_t *t = &trk[k];
    if (jt >= LU_TRACKS || op > LU_REMOVE || x >= trk_len(t) || x >= NSTEP)
        return;
    if (op >= LU_ADD) {
        lu_chord(t, x, op, note, vel, first);
        return;
    }
    if (IS_DRUMK(k)) {
        if (l == LU_NONE)
            l = lane_of_note(note);              /* (DLANE_NONE: a clear takes every lane, a set nothing) */
        if (l >= DRUM_LANES && (op != LU_CLEAR || jt >= LU_LANE0))
            return;
    }
    lu_mark(t);
    fm1_irq_off();
    if (IS_DRUMK(k)) {
        dstep_t *d = &t->dstep[x];
        uint32_t i;
        if (op != LU_CLEAR)
            dstep_set(d, l, vel == 0u || vel > 127u ? LV_NORM : vel_lvl(vel), 0);
        else
            for (i = 0; i < DRUM_LANES; i++)
                if (l >= DRUM_LANES || i == l) {
                    dstep_clr(d, i);
#if FELUCCA_AUTO
                    (void)step_mute_set(t, x, i, 0);   /* (the hit's mute goes with it, as the panel's step_wipe) */
#endif
                }
    } else {
        step_t *s = &t->step[x];
        if (op == LU_CLEAR) {
            s->n = 0;
            s->time = ST_REST;
#if FELUCCA_AUTO
            (void)step_mute_set(t, x, 0, 0);   /* (the step's mute goes with it) */
#endif
        } else {
            if (op == LU_NOTE || !s->n)
                s->note[0] = (uint8_t)(op == LU_NOTE ? note & 127u : 60u);
            if (!s->n)
                s->n = 1;
            s->time = ST_NOTE;
            if (vel && vel <= 127u)
                s->vel = (uint8_t)vel;
            else if (!s->vel)
                s->vel = 100;
        }
    }
    fm1_irq_on();
}

/* Mute held + a step pad (JLAPP_ACT_STEP_MUTE, op 1 muted / 0 on): the store's mute event of the step (a synth step's notes, or the hit of lane `jt`), what the panel's SAVE held on a note does (op_step.c pk_mute:
 * one undo level, IRQ off, step_mute_set). The step keeps its notes and does not play. A full list says PATTERN FULL. The drum track as a whole (no lane) has no hit to name: nothing */
#if FELUCCA_AUTO
static void lu_step_mute(uint32_t jt, uint32_t x, uint32_t on)
{
    uint32_t k = lu_trk(jt), l = lu_lane(jt);
    track_t *t = &trk[k];
    int ok;
    if (jt >= LU_TRACKS || x >= trk_len(t) || x >= NSTEP || (IS_DRUMK(k) && l >= DRUM_LANES))
        return;
    lu_mark(t);
    fm1_irq_off();
    ok = step_mute_set(t, x, IS_DRUMK(k) ? l : 0u, on != 0);
    fm1_irq_on();
    if (!ok)
        ui_lpmsg("PATTERN FULL");
}
#endif

/* ------------------------------------------------------------------ grid speed: the track's step division (SEQ DIV, P_SDIV) --- */
/* jank's 1/4 1/8 1/16 1/32 are the FM-1's DUR indices 10 13 16 19 (core.h DUR_LIST: 1/4 48, 1/8 24, 1/16 12 (the default) and 1/32 6 forty-eighths of a beat; seq.c SLOOP_DIV_DUR). The division is the TRACK's: the
 * drum track's lanes share the drum track's. A write is one undo level (undo.c keeps LEN and DIV with the steps), and the sequencer takes it at the track's next step (seq_den), as the panel's DIV edit */
static const uint8_t LU_GRID_DUR[4] = {10, 13, 16, 19};
static uint32_t lu_grid_of(uint32_t jt)          /* the division of jank's track jt as jank's enum jlapp_grid, JLAPP_GRID_OTHER: none of the four (a triplet, 1/2 ...) */
{
    uint32_t i;
    if (jt >= LU_TRACKS)
        return JLAPP_GRID_OTHER;
    for (i = 0; i < 4u; i++)
        if (trk[lu_trk(jt)].p[P_SDIV] == LU_GRID_DUR[i])
            return i;
    return JLAPP_GRID_OTHER;
}
static void lu_grid_set(uint32_t jt, uint32_t g)
{
    track_t *t;
    if (jt >= LU_TRACKS || g >= 4u)
        return;
    t = &trk[lu_trk(jt)];
    if (t->p[P_SDIV] == LU_GRID_DUR[g])
        return;
    lu_mark(t);
    t->p[P_SDIV] = LU_GRID_DUR[g];
}

/* ------------------------------------------------------------------ the mixer: jank's VOL PAN DEL REV CHR LEVEL --- */
static void lu_masks(uint32_t *mute, uint32_t *solo)   /* the mute and solo masks over jank's tracks: the 4, then the lanes (every pass: Mute and Solo toggle the whole mask) */
{
    uint32_t k, m = 0;
    for (k = 0; k < NTRK; k++)
        m |= (uint32_t)(trk[k].p[P_MUTE] != 0) << k;
    *mute = m | (uint32_t)(dlm_mute & DRUM_LMASK) << LU_LANE0;
    *solo = (song.solo & ((1u << NTRK) - 1u)) | (uint32_t)(dlm_solo & DRUM_LMASK) << LU_LANE0;
}
static int16_t *lu_slot(uint32_t jt, uint32_t p)  /* the value a fader of jank's track jt sets; NULL: none (a lane's sends) */
{
    static const uint8_t ID[6] = {P_LEVEL, P_PAN, P_DLY, P_REV, P_CHOR, P_LEVEL};
    uint32_t l = lu_lane(jt);
    if (p > 5u || jt >= LU_TRACKS)
        return NULL;
    if (jt < NTRK)
        return IS_DRUMK(jt) && ID[p] == P_LEVEL ? &song.g[G_DRLVL] : &trk[jt].p[ID[p]];
#if FELUCCA_DRUM_EDIT
    static int16_t lane_vol;                     /* (a lane's VOL: a mark only; lu_mix_get / lu_mix_set convert its dB) */
    if (l < DRUM_LANES && ID[p] == P_LEVEL)
        return &lane_vol;
#endif
    return NULL;
}
static uint32_t lu_mix_get(uint32_t jt, uint32_t p)
{
    uint32_t l = lu_lane(jt);
    const int16_t *v = lu_slot(jt, p);
    if (l < DRUM_LANES && p == 1u)
        return (uint32_t)clamp(dlm_pan[l] + 64, 0, 127);
#if FELUCCA_DRUM_EDIT
    if (l < DRUM_LANES && v)
        return (uint32_t)((dl.ofs[l][DE_LEVEL] - LU_DB_MIN) * 127 / (LU_DB_MAX - LU_DB_MIN));
#endif
    return v ? (uint32_t)clamp(*v + (p == 1u ? 64 : 0), 0, 127) : 0u;
}
static void lu_mix_set(uint32_t jt, uint32_t p, uint32_t v)
{
    uint32_t l = lu_lane(jt);
    int16_t *s = lu_slot(jt, p);
    if (v > 127u)
        return;
    if (l < DRUM_LANES && p == 1u)
        dlm_set_pan(l, (int32_t)v - 64);
#if FELUCCA_DRUM_EDIT
    else if (l < DRUM_LANES && s)
        dl.ofs[l][DE_LEVEL] = (int8_t)(LU_DB_MIN + ((int32_t)v * (LU_DB_MAX - LU_DB_MIN) + 63) / 127);
#endif
    else if (s)
        *s = (int16_t)((int32_t)v - (p == 1u ? 64 : 0));
}
static void lu_mixer(struct jdl_mixer *o)        /* every track's and lane's faders, the mute and solo masks over jank's tracks */
{
    uint32_t jt, p;
    memset(o, 0, sizeof *o);
    for (jt = 0; jt < LU_TRACKS; jt++)
        for (p = 0; p < 6u; p++)
            ((uint8_t *)&o->t[jt])[p] = (uint8_t)lu_mix_get(jt, p);
    lu_masks(&o->mute, &o->solo);
    o->active = song.sel;
}
_Static_assert(sizeof(struct jdl_mix_track) == 6u, "a mixer row is jank's six faders, in order");
static void lu_mute_set(uint32_t solo, uint32_t mask)   /* the whole new mask over jank's tracks: the 4, then the lanes */
{
    uint32_t k, l;
    for (k = 0; k < NTRK; k++)
        if (!solo)
            trk[k].p[P_MUTE] = (int16_t)(mask >> k & 1u);
    if (solo)
        song.solo = (uint8_t)((song.solo & ~((1u << NTRK) - 1u)) | (mask & ((1u << NTRK) - 1u)));
    for (l = 0; l < DRUM_LANES; l++) {
        if (solo)
            dlm_set_solo(l, (int)(mask >> (LU_LANE0 + l) & 1u));
        else
            dlm_set_mute(l, (int)(mask >> (LU_LANE0 + l) & 1u));
    }
}

/* ------------------------------------------------------------------ delete and undo --- */
/* The Delete button (scene 6) held: the sequencer wipes the track's steps as it enters them, BEFORE they sound (seq.c seq_wipe_ext: the panel's SHIFT2 + REC wipe, which
 * already runs in the sequencer's tick as a single flag test, one undo level for the pass). Jank's track jt: a part, its notes; the drum track as a whole, every lane; a lane, that lane's
 * hits only. The wipe runs while the transport plays; stopped, it waits for the start. on 0 (let go, the Launchpad gone): it ends. */
static void lu_erase(uint32_t jt, uint32_t on)
{
    uint32_t k = lu_trk(jt), l = lu_lane(jt);
    if (!on || jt >= LU_TRACKS || (l != LU_NONE && l >= DRUM_LANES)) {
        seq_wipe_ext(0, 0u, 0u);
        return;
    }
    if (song.sel != k)
        track_select(k);
    seq_wipe_ext(1, k, l != LU_NONE ? 1u << l : ~0u);
}
/* UNDO / REDO (scenes 1 and 2): the panel's own history (op_input.c op_undo: SAVE then HOME / HOME then SAVE), so the screen and the web editor follow. The screen repaints in place (no black fill) */
static void lu_undo(uint32_t redo)
{
    if (!undo_apply((int)redo))
        return;
    sync_reload = 1;
    ui.redraw = 1;
}

/* ------------------------------------------------------------------ record --- */
/* The Record button (scene 8) is the REC key's own arm, the one op_input.c op_rec makes (held, it is the panel's REC ring: lu_rec_ring below): playing, record now on the selected track (rec_begin: song.rec); stopped, armed: the first note played on the selected track
 * starts the take (rec_wait). The pads' notes come through input_on / drum_input, so they are recorded as the panel's and MIDI keys' are
 * (seq.c rec_note, rec_hit); a pad that selects a track moves the arm there (rec_follow). A free take (ft_on) is closed by the REC key
 * only: the button does not touch it (it shows it, lit). */
static uint8_t lu_rec_prev_rec, lu_rec_prev_wait;   /* the arm before the last press (the panel's rh.prev_rec / prev_wait): Record held puts it back */
static void lu_rec(uint32_t on)
{
    lu_rec_prev_rec = song.rec;
    lu_rec_prev_wait = rec_wait;
    if (ft_on)
        return;
    if (!on) {
        song.rec = 0;
        rec_wait = 0;
    } else if (!song.rec && !rec_wait) {
        if (song.playing && arrangement_enabled) {
            ui_lpmsg("STOP THE SONG FIRST");
            return;
        }
        arrangement_enabled = 0;
        if (song.playing)
            rec_begin();
        else
            rec_wait = 1;
    }
}
/* Record HELD (the User 2026-11-29: "on FM1 holding REC for 5 sec with a circle filling up is super nice. we should have the same on fm1 and dn2 via launchpad"): the panel's REC held, run from the Launchpad's button. Jank's core times it (the panel's own
 * numbers, op_state.c RH_ARM_MS 700 and RH_CLEAR_MS 1300) and asks: JLAPP_ACT_REC_RING vel 1 when the ring starts (the tap's arm is undone, the ring is the panel's: the same state (rh), the same drawing (op_draw.c draw_ring: painted in place, no black fill, a
 * message does not cover it: lpm_blocked), on the Launchpad's track or lane), vel 0 when it is let go of early (the ring goes: nothing is cleared), then JLAPP_ACT_REC_CLEAR at its end: what the panel's ring clears (the track's pattern and motion: op_clear_track;
 * a lane's steps, locks and motion: op_clear_lane), one undo level (SAVE then HOME = the Launchpad's UNDO), toast "T2 CLEARED". rec_held (op_input.c) leaves a ring with rh.lp set to this. A free take (ft_on) has no ring, as on the panel */
static void lu_rec_ring(uint32_t jt, uint32_t on)
{
    uint32_t k = lu_trk(jt), l = lu_lane(jt);
    if (!on) {
        if (rh.lp) {
            rh.lp = rh.ring = 0;
            ui.force = 1;                                   /* (as the panel's: let go before the end, the ring is wiped) */
        }
        return;
    }
    if (ft_on || jt >= LU_TRACKS || (l != LU_NONE && l >= DRUM_LANES))
        return;
    song.rec = lu_rec_prev_rec;                             /* the press undone, as rec_held does */
    rec_wait = lu_rec_prev_wait;
    ui.msg_t = 0;
    if (song.sel != k)
        track_select(k);
    rh.on = rh.knob = rh.kdone = rh.motion = rh.scn = 0;
    rh_ring_go();
    rh.lp = 1;
    rh.trk = (uint8_t)k;
    rh.lane = (int8_t)(l != LU_NONE ? (int32_t)l : -1);
}
static void lu_rec_clear(void)
{
    if (!rh.lp || !rh.ring)
        return;
    rh.lp = 0;
    ui.toast_next = 1;                                      /* (what it says: a toast, as the panel's confirmed clear) */
    if (rh.lane >= 0)
        op_clear_lane((uint32_t)rh.lane);
    else
        op_clear_track(rh.trk);
    ui.toast_next = 0;
    rh.ring = 0;
}
static uint8_t lu_rec_bits(void)                 /* jank's JDL_REC_*: armed (waits for a note), recording (a take, or the free take) */
{
    return (uint8_t)((rec_wait ? JDL_REC_ARMED : 0u) | (song.rec != 0u || ft_on ? JDL_REC_RECORDING : 0u));
}

/* ------------------------------------------------------------------ transport, clips, scenes --- */
static void lu_transport(uint32_t play)          /* the panel's PLAY / STOP request */
{
    if (play && !song.playing)
        transport_req = 1;
    else if (!play && song.playing)
        transport_req = 2;
}
#if FELUCCA_PATTERNS && (JLAPP_CLIPS || JLAPP_UNIT_RT)   /* (run time: the FM-1 unit has its clips, jlunit_fm1) */
static uint8_t lu_slot_of(uint32_t v) { return v < PAT_N ? (uint8_t)v : v == PAT_STOP ? JLCL_STOP : JLCL_NONE; }
static uint32_t lu_clips(struct jlcl_track t[JLCL_TRACKS])   /* each track's playing, queued and stored patterns; the scenes stored */
{
    uint32_t k, s, scenes = 0;
    for (k = 0; k < JLCL_TRACKS; k++) {
        t[k] = (struct jlcl_track){JLCL_NONE, JLCL_NONE, 0};
        if (k >= NTRK)
            continue;
        for (s = 0; s < PAT_N; s++)
            t[k].filled |= (uint16_t)((pat_has(k, s) != 0) << s);
        t[k].playing = lu_slot_of(pat_cur[k]);
        t[k].queued = lu_slot_of(pat_req[k]);
    }
    for (s = 0; s < SEC_IDS && s < 32u; s++)
        scenes |= (uint32_t)(project_used(s) != 0) << s;
    return scenes;
}
static void lu_clip(uint32_t k, uint32_t slot, uint32_t when)   /* slot JLCL_NONE: stop; when 0 the pattern's end, 1 the next bar, 2 now */
{
    if (k < NTRK && (slot < PAT_N || slot == JLCL_NONE) && when <= PW_NOW)
        pat_launch(k, slot < PAT_N ? slot : PAT_NONE, when);
}
static void lu_scene(uint32_t n)                 /* cued while playing, loaded when stopped */
{
    if (n < SEC_IDS && project_used(n) && (!song.playing || section_cue(n)) && !song.playing)
        section_load(n);
}
#endif

/* ------------------------------------------------------------------ the notes played (the lights) --- */
static size_t lu_played(struct jdl_note *o, size_t cap)   /* the notes played since, as jank's push (a drum hit: the drum track's and the lane's) */
{
    lv_ev_t e;
    size_t n = 0;
    while (n + 2u <= cap && lv_tap_get(&e)) {
        uint32_t k = e.trk % NTRK, note = e.note, l;
        struct jdl_note x = {(uint8_t)k, e.step, (uint8_t)note, e.vel, (uint8_t)lu_len(k), 0};
        if (IS_DRUMK(k)) {
            if ((l = lane_of_note(note)) >= DRUM_LANES)
                continue;                        /* (a note no lane plays now: the kit changed under it) */
            o[n++] = x;
            x.track = (uint8_t)(LU_LANE0 + l);
        }
        o[n++] = x;
    }
    return n;
}
static void lu_tap(int on)                       /* the tap on (the app shows what plays) or off (what waits dropped) */
{
    lv_tap_q.on = (uint8_t)(on != 0);
    if (!on)
        lu.dropped += lv_tap_drop();
}
#endif
