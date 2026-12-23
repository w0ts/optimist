/* SPDX-License-Identifier: GPL-3.0-only */
/* The Launchpad's step sequencer modes (jank_lpstep.h). */
#include "jank_lpstep.h"
#include "jank_lpstr.h"

#define VEL_OWN 255u                  /* STEP: the track's own velocity and length */
#define LEN_OWN 255u
#define QUAD 4u                        /* the quadrants are 4 x 4 */
#define STEP_ROWS_FROM 4u              /* pad rows 4..7 are the steps */
#define LOOP_PAD_X 4u                  /* the right quadrant is the loop selector: pad i = (3 - y) * 4 + (x - 4), one pad = one block of JLST_BLOCK steps */

void jlst_init(struct jlst *s, enum jlst_kind kind)
{
    memset(s, 0, sizeof *s);
    s->kind = (uint8_t)kind;
    s->paged = 1;                      /* until a unit that carries out a loop says so (jlst_ctx.loop_ok) */
    s->note = -1;
    s->tap_pad = JLST_PAD_NONE;
    for (unsigned i = 0; i < JLST_KEYS; i++)
        s->key_note[i] = -1;
}

/* the read pages sit in JLST_SLOTS slots by page number (page % 3: a window of 32 steps from a step that is not a multiple of 16 spans three pages); a slot holds `page` of `track` */
static int is_of(const struct jlst *s, unsigned page, uint8_t track)
{
    unsigned p = page % JLST_SLOTS;
    return s->have[p] && s->pg[p].page == page && s->pg[p].track == track;
}

/* (jank_lpact.h) the one copy, here: every file that makes acts links this one */
size_t jlapp_act(struct jlapp_act *o, uint8_t kind, uint8_t track, uint8_t note)
{
    memset(o, 0, sizeof *o);
    o->kind = kind;
    o->track = track;
    o->note = note;
    return 1;
}

size_t jlapp_tracks_off(uint16_t *held, struct jlapp_act *out, size_t max)
{
    size_t n = 0;
    for (uint8_t t = 0; t < 16u && n < max; t++)
        if (*held & (1u << t)) {
            *held &= (uint16_t)~(1u << t);
            n += jlapp_act(&out[n], JLAPP_ACT_TRACK_OFF, t, 0);
        }
    return n;
}

int jlapp_played(const struct jlapp_recent *r, unsigned n, uint32_t now_ms, uint8_t track, int note)
{
    for (; n; n--, r++)
        if (r->used && r->track == track && (note < 0 || r->note == note) && (uint32_t)(now_ms - r->at_ms) < JLAPP_PUSH_LIGHT_MS)
            return 1;
    return 0;
}

uint32_t jlapp_next_fade_ms(const struct jlapp_recent *r, unsigned n, uint32_t now_ms)
{
    uint32_t best = 0;
    for (; n; n--, r++) {
        uint32_t age = (uint32_t)(now_ms - r->at_ms), left;
        if (!r->used || age >= JLAPP_PUSH_LIGHT_MS)
            continue;
        left = JLAPP_PUSH_LIGHT_MS - age;
        if (!best || left < best)
            best = left;
    }
    return best;
}

/* ---- the steps ---- */

static int on_drum(const struct jlst_ctx *c);
static unsigned lst_view(const struct jlst *s);
static void lst_section(const struct jlst *s, unsigned *from, unsigned *to);
static int lst_shown(const struct jlst *s, unsigned step);
static uint8_t lst_kind(const struct jlst *s, const struct jlst_ctx *c);

static size_t step_press(struct jlst *s, const struct jlst_ctx *c, unsigned k, struct jlapp_act *out, size_t max)
{
    unsigned step = lst_view(s) + k, abs_page = step / 16u, idx = step % 16u;
    uint8_t track = c->n->track, op, note = 0;
    struct jdl_step *st;
    if (!lst_shown(s, step))
        return 0;                      /* a dark pad (outside the section): nothing there */
    if (max < 1 || !is_of(s, abs_page, track) || abs_page >= s->pages_known)
        return 0;                      /* the Digitone has not told this page of this track yet (the pads may still show the last track's): nothing to toggle */
    st = &s->pg[abs_page % JLST_SLOTS].step[idx];
    if (c->deleting) {
        if (!st->trig)
            return 0;                  /* nothing there to clear: and a Delete press never sets a trig */
        op = JDL_STEP_CLEAR;
    } else if (lst_kind(s, c) == JLST_MELODIC && s->note >= 0 && !on_drum(c)) {
        if (st->trig && st->note == s->note) {
            op = JDL_STEP_CLEAR;
        } else {
            op = JDL_STEP_NOTE;
            note = (uint8_t)s->note;
        }
    } else {
        op = st->trig ? JDL_STEP_CLEAR : JDL_STEP_TRIG;
    }
    jlapp_act(out, JLAPP_ACT_STEP, track, note);
    out->vel = VEL_OWN;
    out->step = (uint8_t)step;
    out->op = op;
    out->len = LEN_OWN;
    st->trig = op != JDL_STEP_CLEAR;   /* shown at once; the next read confirms it */
    if (op == JDL_STEP_NOTE)
        st->note = note;
    st->notes = op == JDL_STEP_CLEAR ? 0u : (st->notes ? st->notes : 1u);   /* (a note set leaves the chord's others) */
    s->edit_on = 1;
    s->edit_ms = c->now_ms;
    return 1;
}

#if JLAPP_CHORD_STEP
#if JLAPP_UNIT_RT
#define CHORD_MAX(c) ((c)->chord_max)  /* the unit's (struct jlunit) */
#else
#if JLAPP_CHORD_MAX > JDL_CHORD_NOTES
#error "JLAPP_CHORD_MAX: at most JDL_CHORD_NOTES"
#endif
#define CHORD_MAX(c) JLAPP_CHORD_MAX
#endif
/* ---- the chord gesture: a melodic step pad HELD shows the step's notes on the keys, a key toggles its note ---- */

static struct jdl_step *hold_step_of(struct jlst *s, const struct jlst_ctx *c)
{
    unsigned abs_page = s->hold_step / 16u;
    if (!is_of(s, abs_page, c->n->track) || abs_page >= s->pages_known)
        return 0;                      /* (the track changed under the hold, or its page went) */
    return &s->pg[abs_page % JLST_SLOTS].step[s->hold_step % 16u];
}

/* the step's note list as far as the unit says it: a listed step (the FM-1) all of them, else only its main note (the Digitone's page) */
static unsigned notes_of(const struct jdl_step *st, uint8_t out[JDL_CHORD_NOTES])
{
    unsigned n = 0;
    if (!st->trig)
        return 0;
    if (st->listed) {
        for (; n < st->notes && n < JDL_CHORD_NOTES; n++)
            out[n] = st->chord[n];
        return n;
    }
    out[0] = st->note;
    return 1;
}
static int chord_has(const struct jdl_step *st, uint8_t note)
{
    uint8_t l[JDL_CHORD_NOTES];
    unsigned n = notes_of(st, l);
    for (unsigned i = 0; i < n; i++)
        if (l[i] == note)
            return 1;
    return 0;
}

/* is `note` one of the notes of the step held (the keys light it) */
static int chord_lit(const struct jlst *s, const struct jlst_ctx *c, int note)
{
    unsigned abs_page = s->hold_step / 16u;
    if (!s->hold_on || note < 0 || !is_of(s, abs_page, c->n->track) || abs_page >= s->pages_known)
        return 0;
    return chord_has(&s->pg[abs_page % JLST_SLOTS].step[s->hold_step % 16u], (uint8_t)note);
}

/* A step pad k was pressed in the melodic mode: nothing is written yet (a press with no key is the step's toggle, made when it is let go); the keys pressed while it is held edit its notes. 1: opened */
static int chord_open(struct jlst *s, const struct jlst_ctx *c, unsigned k, size_t max)
{
    unsigned step = lst_view(s) + k, abs_page = step / 16u;
    if (c->deleting || c->mute_held || lst_kind(s, c) != JLST_MELODIC || on_drum(c) || max < 1 || !lst_shown(s, step) || !is_of(s, abs_page, c->n->track) || abs_page >= s->pages_known)
        return 0;
    s->hold_on = 1;
    s->hold_k = (uint8_t)k;
    s->hold_step = (uint8_t)step;
    s->hold_keys = 0;
    s->hold_ms = c->now_ms;
    s->notes_due = 1;                  /* the notes of the step are read once now */
    s->notes_at = c->now_ms;
    return 1;
}

/* the step held let go (or another pressed, or the pads went): with no key pressed in the hold it is the plain press, made now; returns its acts */
static size_t chord_end(struct jlst *s, const struct jlst_ctx *c, struct jlapp_act *out, size_t max)
{
    size_t n = 0;
    unsigned k = s->hold_k;
    int tap = s->hold_on && !s->hold_keys && (uint32_t)(c->now_ms - s->hold_ms) < JLST_HOLD_TAP_MS;   /* (a pad held longer only looked at the step's notes: it changes nothing) */
    s->hold_on = 0;
    s->notes_due = 0;
    if (tap)
        n = step_press(s, c, k, out, max);
    return n;
}

static void chord_act(struct jlapp_act *out, uint8_t track, uint8_t step, uint8_t op, uint8_t note, uint8_t first)
{
    jlapp_act(out, JLAPP_ACT_STEP, track, note);
    out->vel = VEL_OWN;
    out->step = step;
    out->op = op;
    out->len = first;                  /* a chord op: 1 = the first of a hold (the unit opens its undo level), 0 = the rest of the hold */
}

/* A key (a note) was pressed while the step is held: its note joins the step's chord, or leaves it when it is lit. Returns the acts made (0 or 1); the key's own sound is the caller's.
 * A unit that cannot add or remove (c->chord_add 0: a Digitone without the lpcmd chord ops) sets or clears the ONE note it shows; a step with a chord there says NO CHORD EDIT and is left alone. */
static size_t chord_key(struct jlst *s, const struct jlst_ctx *c, uint8_t note, struct jlapp_act *out, size_t max)
{
    struct jdl_step *st = max < 1 ? 0 : hold_step_of(s, c);
    uint8_t first = !s->hold_keys, track = c->n->track, op;
    int has;
    unsigned i;
    if (!st)
        return 0;
    has = chord_has(st, note);
    if (c->chord_add) {
        if (has) {
            op = JDL_STEP_REMOVE;
            for (i = 0; st->listed && i < st->notes && i < JDL_CHORD_NOTES; i++)
                if (st->chord[i] == note) {
                    for (; i + 1u < st->notes && i + 1u < JDL_CHORD_NOTES; i++)
                        st->chord[i] = st->chord[i + 1u];
                    break;
                }
            st->notes = st->notes ? (uint8_t)(st->notes - 1u) : 0;
            if (!st->notes)
                st->trig = 0;          /* the last note: the trig goes with it */
            else if (st->listed)
                st->note = st->chord[0];
        } else {
            if (st->trig && st->notes >= CHORD_MAX(c)) {
                s->say = JLST_SAY_CHORD_FULL;
                return 0;
            }
            op = JDL_STEP_ADD;
            if (!st->trig)
                st->notes = 0;
            if (st->listed && st->notes < JDL_CHORD_NOTES)
                st->chord[st->notes] = note;
            st->notes++;
            if (st->notes == 1u)
                st->note = note;
            st->trig = 1;
        }
    } else {
        if (st->trig && st->notes > 1u) {
            s->say = JLST_SAY_NO_CHORD_EDIT;
            return 0;
        }
        if (has) {
            op = JDL_STEP_CLEAR;
            st->trig = 0;
            st->notes = 0;
        } else {
            op = JDL_STEP_NOTE;
            st->trig = 1;
            st->notes = 1;
            st->note = note;
        }
    }
    s->hold_keys++;
    s->notes_due = 1;                  /* read what the Digitone made of it, once, after it had its UI pass */
    s->notes_at = c->now_ms + JLST_NOTES_AFTER_MS;
    chord_act(out, track, s->hold_step, op, note, first);
    if (op == JDL_STEP_NOTE || op == JDL_STEP_CLEAR)
        out->len = LEN_OWN;            /* (the wire's ops: the track's own length) */
    s->edit_on = 1;
    s->edit_ms = c->now_ms;
    return 1;
}
#endif

int jlst_take_notes_due(struct jlst *s, uint32_t now_ms, uint8_t *step)
{
#if JLAPP_CHORD_STEP
    if (s->hold_on && s->notes_due && (int32_t)(now_ms - s->notes_at) >= 0) {
        s->notes_due = 0;
        *step = s->hold_step;
        return 1;
    }
#else
    (void)s;
    (void)now_ms;
    (void)step;
#endif
    return 0;
}

void jlst_on_step_notes(struct jlst *s, uint8_t track, const struct jdl_step_notes *sn)
{
#if JLAPP_CHORD_STEP
    unsigned abs_page, n;
    struct jdl_step *st;
    if (!s->hold_on || s->notes_due || sn->step != s->hold_step || sn->track != track)
        return;
    abs_page = sn->step / 16u;
    if (!is_of(s, abs_page, track) || abs_page >= s->pages_known)
        return;
    st = &s->pg[abs_page % JLST_SLOTS].step[sn->step % 16u];
    n = sn->n < JDL_CHORD_NOTES ? sn->n : JDL_CHORD_NOTES;
    st->listed = 1;
    st->trig = sn->n != 0;
    st->notes = (uint8_t)n;
    for (unsigned i = 0; i < JDL_CHORD_NOTES; i++)
        st->chord[i] = i < n ? sn->note[i] : 0u;
    if (n) {
        st->note = sn->note[0];
        if (sn->vel[0] != 255u)
            st->vel = sn->vel[0];
        if (sn->len[0] != 255u)
            st->len = sn->len[0];
    }
#else
    (void)s;
    (void)track;
    (void)sn;
#endif
}

/* Mute held + a step pad (JLAPP_STEP_MUTE units): the step's notes stay and it does not play, or plays again. A step with nothing in it has nothing to mute; the drum track as a whole (no lane
 * chosen) has no hit to name. Shown at once; the next read confirms it */
static size_t step_mute_press(struct jlst *s, const struct jlst_ctx *c, unsigned k, struct jlapp_act *out, size_t max)
{
    unsigned step = lst_view(s) + k, abs_page = step / 16u;
    uint8_t track = c->n->track;
    struct jdl_step *st;
    if (!JLAPP_STEP_MUTE || !c->step_mute || !lst_shown(s, step) || max < 1 || !is_of(s, abs_page, track) || abs_page >= s->pages_known)
        return 0;
    if (on_drum(c) && track < JLN_LANE0)
        return 0;
    st = &s->pg[abs_page % JLST_SLOTS].step[step % 16u];
    if (!st->trig)
        return 0;
    st->muted = (uint8_t)!st->muted;
    s->edit_on = 1;
    s->edit_ms = c->now_ms;
    jlapp_act(out, JLAPP_ACT_STEP_MUTE, track, 0);
    out->step = (uint8_t)step;
    out->op = st->muted;
    return 1;
}

/* ---- the left quadrant: tracks (drums) or a keyboard (melodic) ---- */

/* the parts and lanes layout (jank_lpunit.h) is on and the current track is the drum track or one of its lanes */
static int on_drum(const struct jlst_ctx *c) { return c->lanes && c->n->track >= JLN_DRUM_TRACK; }

/* the pads of the left quadrant are the tracks: always in drum mode, and with the lanes layout in melodic mode too while the current track is a drum one */
static int quad_lanes(const struct jlst *s, const struct jlst_ctx *c) { return lst_kind(s, c) == JLST_DRUM; }

/* the step mode in force: with the parts and lanes layout (the FM-1) it follows the CURRENT track, whatever changed it (the User 2026-11-29: no tapping Custom): the drum track and its
 * lanes are DRUM, a part MELODIC, from the very next frame; else the mode Custom chose (s->kind) */
static uint8_t lst_kind(const struct jlst *s, const struct jlst_ctx *c)
{
    if (c->lanes)
        return on_drum(c) ? JLST_DRUM : JLST_MELODIC;
    return s->kind;
}

/* the track of the quadrant pad (x, y), JLST_PAD_NONE for a pad that stands for none. Reading order, track 1 top left of the quadrant; with the lanes layout (the User 2026-11-29: "only the
 * yellow pads, all the rest dark") the quadrant is the drum track's lanes alone: the lowest lane (the kick) at the bottom left, reading left to right and then upward, the top row and the
 * pads past the last lane dark and doing nothing (a part is chosen with the arrows) */
uint8_t jlst_lanes_track(uint8_t x, uint8_t y)
{
    unsigned i;
    if (x >= QUAD || y >= QUAD - 1u)
        return JLST_PAD_NONE;
    i = y * QUAD + x;
    return i < JLN_LANES ? (uint8_t)(JLN_LANE0 + i) : JLST_PAD_NONE;
}

static uint8_t quad_track(const struct jlst_ctx *c, uint8_t x, uint8_t y)
{
    if (!c->lanes) {
        uint8_t t = (uint8_t)((QUAD - 1u - y) * QUAD + x);
        return JLN_NO_TRACK_OF(c->n, t) ? JLST_PAD_NONE : t;
    }
    return jlst_lanes_track(x, y);
}

/* the pads of the quadrant play (a track's own note) while the transport is stopped, and, with the lanes layout, while the unit records (the hits are to be recorded) */
static int auditions(const struct jlst_ctx *c) { return c->can_play && (!c->transport_playing || (c->lanes && c->recording)); }

static size_t drum_pad(struct jlst *s, const struct jlst_ctx *c, uint8_t x, uint8_t y, uint8_t value, struct jlapp_act *out, size_t max)
{
    uint8_t t = quad_track(c, x, y);
    uint16_t bitv;
    size_t n = 0, need;
    int play;
    if (t == JLST_PAD_NONE)
        return 0;
    bitv = (uint16_t)(1u << t);
    play = auditions(c);
    if (!value) {
        if (!(s->track_held & bitv) || max < 1)
            return 0;
        s->track_held &= (uint16_t)~bitv;
        return jlapp_act(out, JLAPP_ACT_TRACK_OFF, t, 0);
    }
    if (s->track_held & bitv)
        return 0;
    need = (size_t)(t != c->n->track) + (size_t)play;
    if (need > max)
        return 0;
    if (t != c->n->track) {
        c->n->track = t;
        if (c->loop_per_track)
            s->loop_local = 0;         /* the loop shown is the old track's: the unit tells the new one's (jlst_set_loop) */
        n = jlapp_act(out, JLAPP_ACT_SELECT, t, 0);
    }
    if (play) {
        s->track_held |= bitv;
        n += jlapp_act(&out[n], JLAPP_ACT_TRACK_ON, t, 0);
    }
    return n;
}

static size_t key_pad(struct jlst *s, const struct jlst_ctx *c, uint8_t x, uint8_t y, uint8_t value, struct jlapp_act *out, size_t max)
{
    unsigned i = y * QUAD + x;
    struct jln_pad p;
    size_t n;
    if (!value) {
        if (s->key_note[i] < 0 || max < 1)
            return 0;
        jlapp_act(out, JLAPP_ACT_NOTE_OFF, s->key_track[i], (uint8_t)s->key_note[i]);
        s->key_note[i] = -1;
        return 1;
    }
    if (s->key_note[i] >= 0)
        return 0;
    jln_key(c->n, c->scale, i, &p);    /* 16 different notes: no pitch twice, unlike Note mode's overlapping layout */
    if (p.note < 0)
        return 0;
    n = 0;
#if JLAPP_CHORD_STEP
    if (s->hold_on)                    /* a step is held: this key toggles a note of its chord, and is not the picked key (that rule is as it was) */
        n = chord_key(s, c, (uint8_t)p.note, out, max);
    else
#endif
        s->note = p.note;              /* a step press places this note from now on */
    if (!auditions(c) || max < n + 1u)
        return n;
    s->key_note[i] = p.note;
    s->key_track[i] = c->n->track;
    jlapp_act(&out[n], JLAPP_ACT_NOTE_ON, c->n->track, (uint8_t)p.note);
    out[n].vel = value;
    return n + 1u;
}

/* ---- the right quadrant: the loop selector (Launchpad 95's LoopSelectorComponent), a pad = a block of JLST_BLOCK steps ---- */

static unsigned pattern_len(const struct jlst *s);

/* the blocks of the clip, and the pads that can be pressed: the clip's, then (a unit that lengthens its clip) up to its longest pattern */
static unsigned clip_blocks(const struct jlst *s) { return (pattern_len(s) + JLST_BLOCK - 1u) / JLST_BLOCK; }

static unsigned reach_blocks(const struct jlst *s, const struct jlst_ctx *c)
{
    unsigned n = clip_blocks(s), m = c->loop_ok && c->loop_extend ? ((unsigned)c->loop_max + JLST_BLOCK - 1u) / JLST_BLOCK : 0u;
    if (m > JLST_BLOCKS)
        m = JLST_BLOCKS;
    return m > n ? m : n;
}

/* the loop as steps in a pattern of `len`: its first step, *n steps (the whole pattern when there is no loop, or it starts past the end; a loop past the end is cut) */
static unsigned loop_range(const struct jlst *s, unsigned len, unsigned *n)
{
    unsigned lo = s->loop_start, ln = s->loop_len;
    if (!ln || lo >= len) {
        *n = len;
        return 0;
    }
    *n = ln < len - lo ? ln : len - lo;
    return lo;
}

/* 1: a real loop, not the whole pattern */
static int loop_is_set(const struct jlst *s, unsigned len)
{
    unsigned n, lo = loop_range(s, len, &n);
    return lo != 0u || n != len;
}

/* paged view (a unit that carries out no loop: the Digitone's old firmware): the pads show pages first_page and first_page + 1 and a loop pad moves it, as before the section view */
static void view_to(struct jlst *s, unsigned page)
{
    if (page == s->first_page)
        return;
    s->first_page = (uint8_t)page;
    for (unsigned i = 0; i < JLST_SLOTS; i++)
        s->have[i] = 0;
    s->edit_on = 0;
}

/* the section (the loop, or the whole clip) is longer than the pads: the window of JLST_VIEW_STEPS steps that holds block i, counted from the section's first block */
static void view_window_to(struct jlst *s, unsigned i)
{
    unsigned from, to, step = i * JLST_BLOCK, base, w;
    lst_section(s, &from, &to);
    base = from & ~(JLST_BLOCK - 1u);
    if (step < base || step >= to)
        return;                        /* a block outside the section: nothing to show */
    w = (step - base) / JLST_VIEW_STEPS;
    if (w == s->win)
        return;
    s->win = (uint8_t)w;
    for (unsigned k = 0; k < JLST_SLOTS; k++)
        s->have[k] = 0;
    s->edit_on = 0;
    s->hold_on = 0;
}

/* a page holds a loop step: it may be shown (no loop: every page may) */
static int page_in_loop(const struct jlst *s, unsigned page)
{
    unsigned n, len = pattern_len(s), lo = loop_range(s, len, &n);
    return !loop_is_set(s, len) || (page >= lo / 16u && page <= (lo + n - 1u) / 16u);
}

/* the paged view may only be where the loop is: else the loop's first page */
static void view_into_loop(struct jlst *s)
{
    unsigned n, len = pattern_len(s), lo = loop_range(s, len, &n);
    if (!loop_is_set(s, len) || page_in_loop(s, s->first_page) || lo / 16u >= s->pages_known)
        return;
    view_to(s, lo / 16u);
}

/* The steps the top rows can show (the User 2026-11-29): the ACTIVE SECTION, the loop or, with none, the whole clip. The first step of the view (the top left pad) is the section's first
 * step, aligned down to a block of 8; the 4 rows show JLST_VIEW_STEPS steps from there, cut to the section. A press on a loop pad never moves it; the loop does. Paged: the pages as before. */
static void lst_section(const struct jlst *s, unsigned *from, unsigned *to)
{
    unsigned n, len = pattern_len(s), lo = loop_range(s, len, &n);
    if (s->paged) {
        *from = 0;
        *to = len;
        return;
    }
    *from = lo;
    *to = lo + n;
}

static unsigned lst_view(const struct jlst *s)
{
    unsigned from, to;
    if (s->paged)
        return (unsigned)s->first_page * 16u;
    lst_section(s, &from, &to);
    from &= ~(JLST_BLOCK - 1u);
    return from + (unsigned)s->win * JLST_VIEW_STEPS < to ? from + (unsigned)s->win * JLST_VIEW_STEPS : from;   /* (a section longer than the pads: a block pad moved the window, win) */
}

/* the step is on a lit pad of the view: in the window and in the section */
static int lst_shown(const struct jlst *s, unsigned step)
{
    unsigned from, to, v = lst_view(s);
    lst_section(s, &from, &to);
    return step >= v && step < v + JLST_VIEW_STEPS && step >= from && step < to;
}

void jlst_set_loop(struct jlst *s, uint8_t start, uint8_t len, uint32_t now_ms)
{
    if (s->loop_local && (uint32_t)(now_ms - s->loop_ms) < JLST_LOOP_HOLD_MS)
        return;
    s->loop_local = 0;
    unsigned v0 = lst_view(s);
    if (!len)
        start = 0;
    if (start != s->loop_start || len != s->loop_len) {
        s->loop_start = start;
        s->loop_len = len;
        s->offset_src = 0;             /* the playhead's phase was learned for the old loop */
        s->win = 0;                    /* (the window of the pads starts at the new loop's first step) */
    }
    if (s->paged)
        view_into_loop(s);
    if (lst_view(s) != v0)
        s->edit_on = 0;                /* the steps on the pads are other ones now */
}

int jlst_loop_valid(unsigned len, unsigned start, unsigned n)
{
    if (!len || !n || start >= len)
        return 0;
    if (start == 0 && n >= len)
        return 1;                      /* the whole pattern: no loop */
    if (n > len - start)
        n = len - start;
    return len % n == 0;
}

/* blocks lo..hi become the loop: the steps 8 lo .. 8 hi + 7 (all of the clip: no loop). A range that ends past the clip lengthens it to that block's end first. Asks the unit,
 * shows it at once; the view (lst_view) follows the loop. 0 acts (and a RED flash) for a range the unit would play wrongly */
static size_t loop_set(struct jlst *s, const struct jlst_ctx *c, unsigned lo, unsigned hi, struct jlapp_act *out, size_t max)
{
    unsigned len = pattern_len(s), start = lo * JLST_BLOCK, end = (hi + 1u) * JLST_BLOCK, ext = 0, n, whole, v0 = lst_view(s);
    if (max < 1)
        return 0;
    if (hi >= clip_blocks(s)) {        /* past the clip: it becomes as long as the range */
        ext = end;
        len = end;
    }
    if (end > len)
        end = len;                     /* (a last block cut to the clip) */
    n = end - start;
    whole = start == 0 && n >= len;
    if (!whole && c->loop_whole && !jlst_loop_valid(len, start, n)) {   /* a range the unit would play wrongly: nothing is asked, the two pads flash RED */
        s->refuse_on = 1;
        s->refuse_ms = c->now_ms;
        s->refuse_a = (uint8_t)lo;
        s->refuse_b = (uint8_t)hi;
        s->tap_pad = JLST_PAD_NONE;
        return 0;
    }
    jlapp_act(out, JLAPP_ACT_LOOP, c->n->track, (uint8_t)(whole ? 0u : start));
    out->vel = whole ? 0u : (uint8_t)n;
    out->len = (uint8_t)ext;
    out->op = c->loop_per_track != 0;
    if (ext) {                         /* shown at once: the pads past the old end exist, the next read agrees */
        s->ext_len = (uint8_t)ext;
        s->ext_ms = c->now_ms;
        if (s->pages_known < (ext + 15u) / 16u)
            s->pages_known = (uint8_t)((ext + 15u) / 16u);
    }
    if ((whole ? 0u : start) != s->loop_start || (whole ? 0u : n) != s->loop_len)
        s->offset_src = 0;
    s->loop_start = (uint8_t)(whole ? 0u : start);
    s->loop_len = (uint8_t)(whole ? 0u : n);
    s->win = 0;
    s->loop_local = 1;
    s->loop_ms = c->now_ms;
    s->tap_pad = JLST_PAD_NONE;
    if (lst_view(s) != v0)
        s->edit_on = 0;                /* the view follows the loop (lst_view): other steps are on the pads now */
    return 1;
}

static size_t loop_pad(struct jlst *s, const struct jlst_ctx *c, unsigned i, uint8_t value, struct jlapp_act *out, size_t max)
{
    uint16_t bit = (uint16_t)(1u << i);
    unsigned partner;
    if (!value) {
        s->loop_down &= (uint16_t)~bit;
        return 0;
    }
    if (i >= reach_blocks(s, c) || (s->loop_down & bit))
        return 0;                      /* a pad that does not exist, or one that is already down */
    if (c->loop_ok && s->loop_down) {  /* a pad held and a second pressed: the blocks between them. The partner: the one held first, else the lowest still held */
        partner = s->loop_anchor;
        if (!(s->loop_down >> partner & 1u))
            for (partner = 0; !(s->loop_down >> partner & 1u); partner++)
                ;
        s->loop_down |= bit;
        return loop_set(s, c, partner < i ? partner : i, partner < i ? i : partner, out, max);
    }
    if (c->loop_ok && s->tap_pad == i && (uint32_t)(c->now_ms - s->tap_ms) < JLST_TAP_MS) {   /* the same pad twice: that block alone */
        s->loop_down |= bit;
        s->loop_anchor = (uint8_t)i;
        return loop_set(s, c, i, i, out, max);
    }
    if (c->loop_ok) {
        s->loop_down |= bit;
        s->loop_anchor = (uint8_t)i;
        s->tap_pad = (uint8_t)i;
        s->tap_ms = c->now_ms;
    }
    if (s->paged && i < clip_blocks(s) && page_in_loop(s, i / 2u))
        view_to(s, i / 2u);            /* a single press, paged view only: to the page that holds the block */
    else if (!s->paged && i < clip_blocks(s))
        view_window_to(s, i);          /* a loop unit: the section may be longer than the 32 steps of the pads (the User 2026-12-01): a single press shows the window that holds the block */
    return 0;
}

uint8_t jlst_pad_track(const struct jlst *s, const struct jlst_ctx *c, uint8_t x, uint8_t y)
{
    return x < QUAD && y < QUAD && quad_lanes(s, c) ? quad_track(c, x, y) : JLST_PAD_NONE;
}

size_t jlst_pad(struct jlst *s, const struct jlst_ctx *c, uint8_t x, uint8_t y, uint8_t value, struct jlapp_act *out, size_t max)
{
    if (x > 7u || y > 7u)
        return 0;
    s->paged = !c->loop_ok;            /* a unit that carries out no loop: page pads (the view is the page the pads name) */
    if (y >= STEP_ROWS_FROM) {
        unsigned k = (7u - y) * 8u + x;
        size_t n = 0;
#if JLAPP_CHORD_STEP
        if (!value) {                  /* the held step let go: the gesture ends; with no key pressed in it, it was a plain press */
            if (s->hold_on && s->hold_k == k)
                n = chord_end(s, c, out, max);
            return n;
        }
        n = chord_end(s, c, out, max); /* another step pressed while one is held with no key: that one was a plain press */
        if (!c->mute_held && chord_open(s, c, k, max - n))
            return n;
#else
        if (!value)
            return 0;
#endif
        if (c->mute_held)
            return step_mute_press(s, c, k, out, max);
        return n + step_press(s, c, k, out + n, max - n);
    }
    if (x < QUAD) {
        int tracks = quad_lanes(s, c);
        if (!value && tracks && s->key_note[y * QUAD + x] >= 0)
            tracks = 0;                /* a key that went down before the quadrant became the lanes: its end */
        else if (!value && !tracks && s->track_held)
            tracks = 1;                /* ... and a lane pad that went down before it became the keys */
        return tracks ? drum_pad(s, c, x, y, value, out, max) : key_pad(s, c, x, y, value, out, max);
    }
    return loop_pad(s, c, (unsigned)((QUAD - 1u - y) * QUAD + (x - LOOP_PAD_X)), value, out, max);
}

/* ---- the Digitone's answers ---- */

size_t jlst_wanted(const struct jlst *s, uint8_t pages[JLST_WANT_MAX])
{
    size_t n = 0;
    unsigned from, to, v, last;
    if (!s->pages_known) {
        pages[0] = 0;
        return 1;
    }
    v = lst_view(s);
    lst_section(s, &from, &to);
    last = v + JLST_VIEW_STEPS - 1u;   /* the pages the lit pads need: the window cut to the section */
    if (to && last > to - 1u)
        last = to - 1u;
    for (unsigned p = v / 16u; p <= last / 16u && p < s->pages_known && n < JLST_WANT_MAX; p++)
        pages[n++] = (uint8_t)p;
    if (!n) {                          /* (nothing lit): the first page there is, so the length is read */
        pages[0] = (uint8_t)(v / 16u < s->pages_known ? v / 16u : s->pages_known - 1u);
        n = 1;
    }
    return n;
}

void jlst_on_page(struct jlst *s, uint8_t track, const struct jdl_page *pg, uint32_t now_ms)
{
    unsigned v, slot;
    if (pg->track != track || pg->page >= JLST_PAGES || pg->pages == 0 || pg->pages > JLST_PAGES)
        return;
    if (s->ext_len && (pg->length >= s->ext_len || (uint32_t)(now_ms - s->ext_ms) >= JLST_LOOP_HOLD_MS))
        s->ext_len = 0;                /* the unit has the longer clip (or the extension did not happen): what it says goes */
    s->pages_known = pg->pages;
    s->length = pg->length;            /* (0: the pages' worth) */
    if (s->ext_len && s->pages_known < (s->ext_len + 15u) / 16u)
        s->pages_known = (uint8_t)((s->ext_len + 15u) / 16u);
    if (s->paged && s->first_page >= s->pages_known) {  /* a shorter pattern: the last page */
        s->first_page = (uint8_t)(s->pages_known - 1u);
        for (unsigned i = 0; i < JLST_SLOTS; i++)
            s->have[i] = 0;
    }
    jlst_set_loop(s, pg->loop_start, pg->loop_len, now_ms);   /* (an old Digitone sends none: 0) */
    v = lst_view(s);
    if (pg->page < v / 16u || pg->page > (v + JLST_VIEW_STEPS - 1u) / 16u)
        return;                        /* a page outside the window */
    slot = pg->page % JLST_SLOTS;
    if (is_of(s, pg->page, track) && s->edit_on && (uint32_t)(now_ms - s->edit_ms) < JLST_EDIT_HOLD_MS)
        return;                        /* what a press just changed (on this very track): the next read will agree */
#if JLAPP_CHORD_STEP
    {                                  /* the held step's notes came from STEP NOTES (listed); STEPS lists only the main note: keep the list while the count agrees */
        unsigned h = s->hold_step % 16u;
        const struct jdl_step *old = &s->pg[slot].step[h];
        const struct jdl_step *now = &pg->step[h];
        int keep = s->hold_on && s->hold_step / 16u == pg->page && is_of(s, pg->page, track) && old->listed && !now->listed && now->trig == old->trig && now->notes == old->notes;
        uint8_t list[JDL_CHORD_NOTES];
        for (unsigned i = 0; i < JDL_CHORD_NOTES; i++)
            list[i] = old->chord[i];
        s->pg[slot] = *pg;
        if (keep) {
            s->pg[slot].step[h].listed = 1;
            for (unsigned i = 0; i < JDL_CHORD_NOTES; i++)
                s->pg[slot].step[h].chord[i] = list[i];
        }
    }
#else
    s->pg[slot] = *pg;
#endif
    s->have[slot] = 1;
    s->pages_ms = now_ms;
    s->stale = 0;
    s->edit_on = 0;                    /* a page that was read replaces whatever a press showed */
}

int jlst_take_stale(struct jlst *s)
{
    int r = s->stale;
    s->stale = 0;
    return r;
}

int jlst_urgent(const struct jlst *s, uint8_t track)
{
    uint8_t pages[JLST_WANT_MAX];
    size_t n = jlst_wanted(s, pages);
    for (size_t i = 0; i < n; i++)
        if (!is_of(s, pages[i], track))
            return 1;
    return 0;
}

/* the pattern's length in steps, from what the Digitone said for the track (0: not known); a clip extension just asked for counts until a read agrees */
static unsigned pattern_len(const struct jlst *s)
{
    unsigned len = s->length ? s->length : s->pages_known * 16u;
    return len && s->ext_len > len ? s->ext_len : len;
}

/* where `step` is in the loop (the steps the sequencer cycles through: the whole pattern, or the loop cut to the length), -1 when it is not in it */
static int loop_index(const struct jlst *s, unsigned len, unsigned step)
{
    unsigned n, lo = loop_range(s, len, &n);
    return step >= lo && step < lo + n ? (int)(step - lo) : -1;
}

/* the clock the playhead goes by, in sixteenths, and which one it is (0: none): the Digitone's own while its ticks come, else Jank's session beat */
static unsigned base16(const struct jlst *s, uint32_t now_ms, uint32_t *base)
{
    if (JLAPP_HAS_DN2 && s->rt_run && (uint32_t)(now_ms - s->rt_last_ms) < JLST_RT_ALIVE_MS) {   /* (the Digitone's clock: jank's; another unit's playhead runs on jlapp_set_beat) */
        *base = s->rt_ticks / JLST_TICKS_PER_STEP;
        return 2;
    }
    if (s->run) {
        *base = s->tick16;
        return 1;
    }
    return 0;
}

void jlst_on_push(struct jlst *s, uint8_t track, uint8_t step, uint32_t now_ms)
{
    unsigned len = pattern_len(s);
    uint32_t base = 0;
    unsigned src = base16(s, now_ms, &base);
    int at = loop_index(s, len, step);
    if (is_of(s, step / 16u, track) && !s->pg[(step / 16u) % JLST_SLOTS].step[step % 16u].trig)
        s->stale = 1;                  /* the Digitone plays a trig the page does not show: it was set there (no push says so): read the page now */
    s->head_on = 1;
    s->head_track = track;
    s->head_step = step;
    s->head_ms = now_ms;
    if (src && len && step < len && at >= 0) {   /* a pushed note's step is exact: the clock's phase is learned from it (its place in the loop) */
        unsigned n;
        loop_range(s, len, &n);
        s->offset = (uint8_t)(((unsigned)at + n - base % n) % n);
        s->offset_src = (uint8_t)src;
    }
}

#if JLAPP_HAS_DN2
void jlst_on_rt(struct jlst *s, uint8_t byte, uint32_t now_ms)
{
    if (byte == 0xFAu) {
        s->rt_run = 1;
        s->rt_ticks = 0;
        s->rt_starts++;
    } else if (byte == 0xFBu) {
        s->rt_run = 1;
    } else if (byte == 0xFCu) {
        s->rt_run = 0;
        s->rt_stops++;
    } else if (byte == 0xF8u) {
        s->rt_clocks++;
        s->rt_last_ms = now_ms;
        if (s->rt_run)
            s->rt_ticks++;
    }
}
#endif

void jlst_set_clock(struct jlst *s, int running, uint32_t tick16)
{
    s->run = running != 0;
    s->tick16 = tick16;
}

size_t jlst_release(struct jlst *s, struct jlapp_act *out, size_t max)
{
    size_t n = 0;
    s->loop_down = 0;
    s->tap_pad = JLST_PAD_NONE;
#if JLAPP_CHORD_STEP
    s->hold_on = 0;
    s->notes_due = 0;
#endif
    for (unsigned i = 0; i < JLST_KEYS && n < max; i++)
        if (s->key_note[i] >= 0) {
            n += jlapp_act(&out[n], JLAPP_ACT_NOTE_OFF, s->key_track[i], (uint8_t)s->key_note[i]);
            s->key_note[i] = -1;
        }
    return n + jlapp_tracks_off(&s->track_held, out + n, max - n);
}

/* ---- lights ---- */

/* the step the sequencer is at by the clock (absolute), -1 when no clock is known: the loop's steps in order, the phase from the last pushed note */
static int playhead(const struct jlst *s, uint32_t now_ms)
{
    uint32_t base = 0;
    unsigned src = base16(s, now_ms, &base), len = pattern_len(s), n;
    unsigned lo;
    if (!src || !len)
        return -1;
    lo = loop_range(s, len, &n);
    return (int)(lo + (base + (s->offset_src == src ? s->offset : 0u)) % n);
}

static uint8_t step_colour(const struct jlst *s, const struct jlst_ctx *c, unsigned k)
{
    unsigned abs_step = lst_view(s) + k, abs_page = abs_step / 16u, slot = abs_page % JLST_SLOTS;
    const struct jdl_step *st;
    if (!lst_shown(s, abs_step))
        return 0;                      /* outside the section (or past the pattern's length) */
    if (!s->have[slot] || s->pg[slot].page != abs_page || abs_page >= s->pages_known)
        return 0;
    if (s->pg[slot].track != c->n->track && (uint32_t)(c->now_ms - s->pages_ms) >= JLST_STALE_MS)
        return 0;                      /* the last track's steps have waited long enough for the new track's pages (no live control?): dark, not wrong */
    st = &s->pg[slot].step[abs_step % 16u];
#if JLAPP_CHORD_STEP
    if (s->hold_on && s->hold_k == k)
        return JLST_COLOR_HEAD;        /* the step held: white, whatever it holds */
#endif
    {
        int ph = playhead(s, c->now_ms);
        if (ph >= 0) {                 /* the playhead: where the clock says the sequencer is, on every step, whether it plays a note or not */
            if (abs_step == (unsigned)ph)
                return st->trig && !st->muted ? JLST_COLOR_PLAYHEAD_NOTE : JLST_COLOR_PLAYHEAD;   /* (a muted step plays nothing) */
        } else if (s->head_on && s->head_track == c->n->track && s->head_step == abs_step && (uint32_t)(c->now_ms - s->head_ms) < JLST_HEAD_MS) {
            return JLST_COLOR_HEAD;    /* no clock to go by: only the step that just played a note */
        }
    }
    return st->trig ? (st->muted ? JLST_COLOR_MUTED : JLST_COLOR_ON) : JLST_COLOR_OFF;
}

/* a note of this track (and this pitch, unless note < 0) that the Digitone played in the last JLST_HEAD_MS */
static int played_lately(const struct jlst_ctx *c, uint8_t track, int note) { return jlapp_played(c->recent, c->recent_n, c->now_ms, track, note); }

uint8_t jlst_track_pad_colour(int muted, int cued, int selected, int played, uint8_t plain)
{
    if (muted)
        return played ? JLST_PAD_MUTED_PLAYED : selected ? JLST_PAD_MUTED_SELECTED : JLST_PAD_MUTED;
    if (cued)
        return played ? JLST_PAD_CUED_PLAYED : selected ? JLST_PAD_CUED_SELECTED : JLST_PAD_CUED;
    if (played)
        return JLST_PAD_PLAYED;
    return selected ? JLST_PAD_SELECTED : plain;
}

static uint8_t quadrant_colour(const struct jlst *s, const struct jlst_ctx *c, uint8_t x, uint8_t y)
{
    unsigned i = y * QUAD + x;
    if (quad_lanes(s, c)) {
        uint8_t t = quad_track(c, x, y);
        if (t == JLST_PAD_NONE)
            return 0;
        if (!c->lanes) {               /* the 16 tracks (the Digitone): jlst_track_pad_colour; the cue is shown whenever the unit reports one (cue_shown), not only while scene 7 is held */
            int on = t < 32u;
            return jlst_track_pad_colour(on && ((c->mute >> t) & 1u), on && c->cue_shown && ((c->cue >> t) & 1u), t == c->n->track,
                                         (s->track_held & (1u << t)) || played_lately(c, t, -1), JLST_PAD_PLAIN);
        }
        if (c->cue_held && t < 32u && ((c->cue >> t) & 1u))   /* scene 7 held: a cued track's pad is the cue's purple */
            return JLST_COLOR_CUE;
        if (t < 32u && ((c->mute >> t) & 1u))   /* a muted track / lane: RED_THIRD, the current one RED_HALF */
            return t == c->n->track ? JLST_COLOR_MUTED_CURRENT : JLST_COLOR_MUTED;
        if ((s->track_held & (1u << t)) || played_lately(c, t, -1))   /* a pad that is down, or a track that plays: RED, as Launchpad 95's playing note */
            return JLST_COLOR_TRACK_PLAYING;
        return t == c->n->track ? JLST_COLOR_TRACK_CURRENT : JLST_COLOR_TRACK_IDLE;
    } else {
        struct jln_pad p;
        jln_key(c->n, c->scale, i, &p);
        if (p.note < 0)
            return 0;
#if JLAPP_CHORD_STEP
        if (chord_lit(s, c, p.note))   /* a step is held: the notes it holds */
            return JLST_COLOR_CHORD;
#endif
        if (s->key_note[i] >= 0 || played_lately(c, c->n->track, p.note))   /* a key that is down, or a pitch the track plays (every key of that pitch) */
            return JLST_COLOR_TRACK_PLAYING;
        return p.note == s->note ? JLST_COLOR_HEAD : jln_color(&p, 0);
    }
}

/* a loop pad (the User 2026-11-29: "it should only display in white the active section"): WHITE for a block of the active section (the loop's blocks, or every block of the clip when there is
 * no loop), every other pad DARK: outside the loop, and beyond the clip (those stay pressable: they extend the clip when a range ends there). No green, grey or playhead colour. A refused
 * range flashes RED. Paged view (a unit that carries out no loop): the old page pads, the pages in the view GREEN, the others of the clip GREEN_THIRD, the page with the playhead PURPLE */
static uint8_t loop_colour(const struct jlst *s, const struct jlst_ctx *c, unsigned i)
{
    unsigned n, len, lo, first = i * JLST_BLOCK;
    if (i >= reach_blocks(s, c))
        return 0;
    if (s->refuse_on && (i == s->refuse_a || i == s->refuse_b) && (uint32_t)(c->now_ms - s->refuse_ms) < JLST_REFUSE_MS)
        return JLST_COLOR_TRACK_PLAYING;   /* a refused range: its two pads flash RED */
    if (i >= clip_blocks(s))
        return 0;
    if (!s->paged) {
        len = pattern_len(s);
        lo = loop_range(s, len, &n);
        return first < lo + n && first + JLST_BLOCK > lo ? JLST_COLOR_SECTION : 0;
    }
    len = pattern_len(s);
    lo = loop_range(s, len, &n);
    if (loop_is_set(s, len) && !(first < lo + n && first + JLST_BLOCK > lo))
        return 0;                      /* outside the loop: it does not play */
    {
        int ph = playhead(s, c->now_ms);
        if (ph >= 0 && (unsigned)ph / JLST_BLOCK == i)
            return JLST_COLOR_PAGE_PLAY;
    }
    return i / 2u == s->first_page || i / 2u == s->first_page + 1u ? JLST_COLOR_PAGE_ON : JLST_COLOR_PAGE_LOOP;
}

void jlst_frame(const struct jlst *s, const struct jlst_ctx *c, struct jlx_frame *f)
{
    for (uint8_t y = 0; y < 8u; y++)
        for (uint8_t x = 0; x < 8u; x++) {
            uint8_t col = 0;
            if (y >= STEP_ROWS_FROM)
                col = step_colour(s, c, (7u - y) * 8u + x);
            else if (x < QUAD)
                col = quadrant_colour(s, c, x, y);
            else
                col = loop_colour(s, c, (unsigned)((QUAD - 1u - y) * QUAD + (x - LOOP_PAD_X)));
            f->led[JLX_PAD0 + y * 8u + x].color = col;
        }
}
