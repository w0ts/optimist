/* SPDX-License-Identifier: GPL-3.0-only */
/* The Launchpad's step sequencer modes (jank_lpstep.h). */
#include "jank_lpstep.h"
#include "jank_lpstr.h"

#define VEL_OWN 255u                  /* STEP: the track's own velocity and length */
#define LEN_OWN 255u
#define QUAD 4u                        /* the quadrants are 4 x 4 */
#define STEP_ROWS_FROM 4u              /* pad rows 4..7 are the steps */
#define LOOP_PAD_X 4u                  /* the right quadrant is the loop selector: pad i = (3 - y) * 4 + (x - 4), one pad = one page */

void jlst_init(struct jlst *s, enum jlst_kind kind)
{
    memset(s, 0, sizeof *s);
    s->kind = (uint8_t)kind;
    s->note = -1;
    s->tap_pad = JLST_LOOP_NONE;
    for (unsigned i = 0; i < JLST_KEYS; i++)
        s->key_note[i] = -1;
}

/* page p holds a page of `track` */
static int is_of(const struct jlst *s, unsigned p, uint8_t track) { return s->have[p] && s->pg[p].track == track; }

/* (jank_lpact.h) the one copy, here: every file that makes acts links this one */
size_t jlapp_act(struct jlapp_act *o, uint8_t kind, uint8_t track, uint8_t note)
{
    memset(o, 0, sizeof *o);
    o->kind = kind;
    o->track = track;
    o->note = note;
    return 1;
}

uint16_t jlapp_loop_mask(const struct jlapp_act *a)
{
    if (a->kind != JLAPP_ACT_LOOP || a->vel == JLST_LOOP_NONE || a->note > a->vel || a->vel >= 16u)
        return 0;
    return (uint16_t)(((1u << (a->vel + 1u)) - 1u) & ~((1u << a->note) - 1u));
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

/* ---- the steps ---- */

static size_t step_press(struct jlst *s, const struct jlst_ctx *c, unsigned k, struct jlapp_act *out, size_t max)
{
    unsigned p = k / 16u, idx = k % 16u, abs_page = s->first_page + p;
    uint8_t track = c->n->track, op, note = 0;
    struct jdl_step *st;
    if (max < 1 || !is_of(s, p, track) || abs_page >= s->pages_known)
        return 0;                      /* the Digitone has not told this page of this track yet (the pads may still show the last track's): nothing to toggle */
    st = &s->pg[p].step[idx];
    if (c->deleting) {
        if (!st->trig)
            return 0;                  /* nothing there to clear: and a Delete press never sets a trig */
        op = JDL_STEP_CLEAR;
    } else if (s->kind == JLST_MELODIC && s->note >= 0) {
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
    out->step = (uint8_t)(abs_page * 16u + idx);
    out->op = op;
    out->len = LEN_OWN;
    st->trig = op != JDL_STEP_CLEAR;   /* shown at once; the next read confirms it */
    if (op == JDL_STEP_NOTE)
        st->note = note;
    s->edit_on = 1;
    s->edit_ms = c->now_ms;
    return 1;
}

/* ---- the left quadrant: tracks (drums) or a keyboard (melodic) ---- */

static int auditions(const struct jlst_ctx *c) { return c->can_play && !c->transport_playing; }

static size_t drum_pad(struct jlst *s, const struct jlst_ctx *c, uint8_t x, uint8_t y, uint8_t value, struct jlapp_act *out, size_t max)
{
    uint8_t t = (uint8_t)((QUAD - 1u - y) * QUAD + x);     /* reading order: track 1 top left of the quadrant; past the unit's last: nothing */
    uint16_t bitv = (uint16_t)(1u << t);
    size_t n = 0, need;
    int play = auditions(c);
    if (JLN_NO_TRACK(t))
        return 0;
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
    s->note = p.note;                  /* a step press places this note from now on */
    if (!auditions(c) || max < 1)
        return 0;
    s->key_note[i] = p.note;
    s->key_track[i] = c->n->track;
    jlapp_act(out, JLAPP_ACT_NOTE_ON, c->n->track, (uint8_t)p.note);
    out->vel = value;
    return 1;
}

/* ---- the right quadrant: the loop selector (Launchpad 95's LoopSelectorComponent) ---- */

/* the pads that exist: the pattern's pages (JLST_PAGES before the first read) */
static unsigned loop_pages(const struct jlst *s) { return s->pages_known ? s->pages_known : JLST_PAGES; }

static void view_to(struct jlst *s, unsigned page)
{
    if (page == s->first_page)
        return;
    s->first_page = (uint8_t)page;
    s->have[0] = s->have[1] = 0;
    s->edit_on = 0;
}

/* the view may only be where the loop is: else the loop's first page at or after it, else its first */
static void view_into_loop(struct jlst *s)
{
    unsigned p, first = 16u;
    if (!s->loop_mask || (s->loop_mask >> s->first_page & 1u))
        return;
    for (p = 0; p < 16u; p++)
        if ((s->loop_mask >> p & 1u) && (first == 16u || p >= s->first_page)) {
            first = p;
            if (p >= s->first_page)
                break;
        }
    if (first < 16u)
        view_to(s, first);
}

void jlst_set_loop(struct jlst *s, uint16_t mask, uint32_t now_ms)
{
    if (s->loop_local && (uint32_t)(now_ms - s->loop_ms) < JLST_LOOP_HOLD_MS)
        return;
    s->loop_local = 0;
    if (s->pages_known)
        mask &= (uint16_t)((1u << s->pages_known) - 1u);
    if (mask != s->loop_mask) {
        s->loop_mask = mask;
        s->offset_src = 0;             /* the playhead's phase was learned for the old loop */
    }
    view_into_loop(s);
}

static unsigned pattern_len(const struct jlst *s);

int jlst_loop_valid(unsigned len, unsigned lo, unsigned hi)
{
    unsigned first = lo * 16u, end = (hi + 1u) * 16u, n;
    if (!len || lo > hi || first >= len)
        return 0;
    if (lo == 0 && end >= len)
        return 1;                      /* the whole pattern: no loop */
    n = (end < len ? end : len) - first;
    return len % n == 0;
}

/* pages lo..hi become the loop (all of the pattern's: no loop): asks the unit, shows it at once, and the view goes to its first page */
static size_t loop_set(struct jlst *s, const struct jlst_ctx *c, unsigned lo, unsigned hi, struct jlapp_act *out, size_t max)
{
    unsigned whole = (1u << loop_pages(s)) - 1u, m = ((1u << (hi + 1u)) - 1u) & ~((1u << lo) - 1u);
    if (max < 1)
        return 0;
    if (m == whole)
        m = 0;
    if (m && c->loop_whole && !jlst_loop_valid(pattern_len(s), lo, hi)) {   /* a range the unit would play wrongly: nothing is asked, the two pads flash RED */
        s->refuse_on = 1;
        s->refuse_ms = c->now_ms;
        s->refuse_a = (uint8_t)lo;
        s->refuse_b = (uint8_t)hi;
        s->tap_pad = JLST_LOOP_NONE;
        return 0;
    }
    jlapp_act(out, JLAPP_ACT_LOOP, c->n->track, (uint8_t)(m ? lo : 0u));
    out->vel = m ? (uint8_t)hi : JLST_LOOP_NONE;
    out->op = c->loop_per_track != 0;
    if ((uint16_t)m != s->loop_mask)
        s->offset_src = 0;
    s->loop_mask = (uint16_t)m;
    s->loop_local = 1;
    s->loop_ms = c->now_ms;
    s->tap_pad = JLST_LOOP_NONE;
    view_to(s, m ? lo : 0u);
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
    if (i >= loop_pages(s) || (s->loop_down & bit))
        return 0;                      /* a pad that does not exist, or one that is already down */
    if (c->loop_ok && s->loop_down) {  /* a pad held and a second pressed: the pages between them. The partner: the one held first, else the lowest still held */
        partner = s->loop_anchor;
        if (!(s->loop_down >> partner & 1u))
            for (partner = 0; !(s->loop_down >> partner & 1u); partner++)
                ;
        s->loop_down |= bit;
        return loop_set(s, c, partner < i ? partner : i, partner < i ? i : partner, out, max);
    }
    if (c->loop_ok && s->tap_pad == i && (uint32_t)(c->now_ms - s->tap_ms) < JLST_TAP_MS) {   /* the same pad twice: that page alone */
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
    if (!s->loop_mask || (s->loop_mask & bit))
        view_to(s, i);                 /* a single press: the view only, and only inside the loop */
    return 0;
}

size_t jlst_pad(struct jlst *s, const struct jlst_ctx *c, uint8_t x, uint8_t y, uint8_t value, struct jlapp_act *out, size_t max)
{
    if (x > 7u || y > 7u)
        return 0;
    if (y >= STEP_ROWS_FROM)
        return value ? step_press(s, c, (7u - y) * 8u + x, out, max) : 0;
    if (x < QUAD)
        return s->kind == JLST_DRUM ? drum_pad(s, c, x, y, value, out, max) : key_pad(s, c, x, y, value, out, max);
    return loop_pad(s, c, (unsigned)((QUAD - 1u - y) * QUAD + (x - LOOP_PAD_X)), value, out, max);
}

/* ---- the Digitone's answers ---- */

size_t jlst_wanted(const struct jlst *s, uint8_t pages[2])
{
    size_t n = 0;
    if (!s->pages_known) {
        pages[0] = 0;
        return 1;
    }
    if (s->first_page < s->pages_known)
        pages[n++] = s->first_page;
    if (s->first_page + 1u < s->pages_known)
        pages[n++] = (uint8_t)(s->first_page + 1u);
    return n;
}

void jlst_on_page(struct jlst *s, uint8_t track, const struct jdl_page *pg, uint32_t now_ms)
{
    if (pg->track != track || pg->page >= JLST_PAGES || pg->pages == 0 || pg->pages > JLST_PAGES)
        return;
    s->pages_known = pg->pages;
    if (s->first_page >= pg->pages) {  /* a shorter pattern: the last page */
        s->first_page = (uint8_t)(pg->pages - 1u);
        s->have[0] = s->have[1] = 0;
    }
    jlst_set_loop(s, pg->loop_mask, now_ms);   /* (an old Digitone sends none: 0) */
    for (unsigned i = 0; i < 2u; i++) {
        if (pg->page != s->first_page + i)
            continue;
        if (is_of(s, i, track) && s->edit_on && (uint32_t)(now_ms - s->edit_ms) < JLST_EDIT_HOLD_MS)
            continue;                  /* what a press just changed (on this very track): the next read will agree */
        s->pg[i] = *pg;
        s->have[i] = 1;
        s->pages_ms = now_ms;
        s->edit_on = 0;                /* a page that was read replaces whatever a press showed */
    }
}

int jlst_urgent(const struct jlst *s, uint8_t track)
{
    uint8_t pages[2];
    size_t n = jlst_wanted(s, pages);
    for (size_t i = 0; i < n; i++) {
        unsigned idx = (unsigned)pages[i] - s->first_page;   /* before the first read page 0 is wanted whatever the window says: no slot then */
        if (idx > 1u || !is_of(s, idx, track))
            return 1;
    }
    return 0;
}

/* the pattern's length in steps, from what the Digitone said for the track (0: not known) */
static unsigned pattern_len(const struct jlst *s)
{
    for (unsigned i = 0; i < 2u; i++)
        if (s->have[i] && s->pg[i].length)
            return s->pg[i].length;
    return s->pages_known * 16u;
}

/* the steps the sequencer cycles through: the whole pattern, or the pages of the loop (a page past the length cut short). mask: the loop's pages that exist, 0 for none */
static uint16_t loop_mask_of(const struct jlst *s, unsigned len) { return (uint16_t)(s->loop_mask & ((1u << ((len + 15u) / 16u)) - 1u)); }

static unsigned loop_page_len(unsigned len, unsigned p) { return len - p * 16u < 16u ? len - p * 16u : 16u; }

static unsigned loop_count(uint16_t mask, unsigned len)
{
    unsigned n = 0;
    if (!mask)
        return len;
    for (unsigned p = 0; p * 16u < len; p++)
        if (mask >> p & 1u)
            n += loop_page_len(len, p);
    return n;
}

/* the k-th step of the loop (k < loop_count) */
static unsigned loop_nth(uint16_t mask, unsigned len, unsigned k)
{
    if (!mask)
        return k;
    for (unsigned p = 0; p * 16u < len; p++)
        if (mask >> p & 1u) {
            unsigned c = loop_page_len(len, p);
            if (k < c)
                return p * 16u + k;
            k -= c;
        }
    return 0;
}

/* where `step` is in the loop, -1 when it is not in it */
static int loop_index(uint16_t mask, unsigned len, unsigned step)
{
    unsigned k = 0;
    if (!mask)
        return (int)step;
    for (unsigned p = 0; p * 16u < len; p++)
        if (mask >> p & 1u) {
            if (step / 16u == p)
                return (int)(k + step % 16u);
            k += loop_page_len(len, p);
        }
    return -1;
}

/* the clock the playhead goes by, in sixteenths, and which one it is (0: none): the Digitone's own while its ticks come, else Jank's session beat */
static unsigned base16(const struct jlst *s, uint32_t now_ms, uint32_t *base)
{
    if (!JLAPP_CLIPS && s->rt_run && (uint32_t)(now_ms - s->rt_last_ms) < JLST_RT_ALIVE_MS) {   /* (the Digitone's clock: jank's; another unit's playhead runs on jlapp_set_beat) */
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
    uint16_t lm = loop_mask_of(s, len);
    int at = loop_index(lm, len, step);
    s->head_on = 1;
    s->head_track = track;
    s->head_step = step;
    s->head_ms = now_ms;
    if (src && len && step < len && at >= 0) {   /* a pushed note's step is exact: the clock's phase is learned from it (its place in the loop) */
        unsigned n = loop_count(lm, len);
        s->offset = (uint8_t)(((unsigned)at + n - base % n) % n);
        s->offset_src = (uint8_t)src;
    }
}

#if !JLAPP_CLIPS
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
    s->tap_pad = JLST_LOOP_NONE;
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
    uint16_t lm;
    if (!src || !len)
        return -1;
    lm = loop_mask_of(s, len);
    n = loop_count(lm, len);
    return (int)loop_nth(lm, len, (base + (s->offset_src == src ? s->offset : 0u)) % n);
}

static uint8_t step_colour(const struct jlst *s, const struct jlst_ctx *c, unsigned k)
{
    unsigned p = k / 16u, idx = k % 16u, abs_page = s->first_page + p, abs_step = abs_page * 16u + idx;
    const struct jdl_step *st;
    if (!s->have[p] || abs_page >= s->pages_known)
        return 0;
    if (s->pg[p].track != c->n->track && (uint32_t)(c->now_ms - s->pages_ms) >= JLST_STALE_MS)
        return 0;                      /* the last track's steps have waited long enough for the new track's pages (no live control?): dark, not wrong */
    if (s->pg[p].length && abs_step >= s->pg[p].length)
        return 0;                      /* past the pattern's length */
    st = &s->pg[p].step[idx];
    {
        int ph = playhead(s, c->now_ms);
        if (ph >= 0) {                 /* the playhead: where the clock says the sequencer is, on every step, whether it plays a note or not */
            if (abs_step == (unsigned)ph)
                return st->trig ? JLST_COLOR_PLAYHEAD_NOTE : JLST_COLOR_PLAYHEAD;
        } else if (s->head_on && s->head_track == c->n->track && s->head_step == abs_step && (uint32_t)(c->now_ms - s->head_ms) < JLST_HEAD_MS) {
            return JLST_COLOR_HEAD;    /* no clock to go by: only the step that just played a note */
        }
    }
    return st->trig ? JLST_COLOR_ON : JLST_COLOR_OFF;
}

/* a note of this track (and this pitch, unless note < 0) that the Digitone played in the last JLST_HEAD_MS */
static int played_lately(const struct jlst_ctx *c, uint8_t track, int note) { return jlapp_played(c->recent, c->recent_n, c->now_ms, track, note); }

static uint8_t quadrant_colour(const struct jlst *s, const struct jlst_ctx *c, uint8_t x, uint8_t y)
{
    unsigned i = y * QUAD + x;
    if (s->kind == JLST_DRUM) {
        uint8_t t = (uint8_t)((QUAD - 1u - y) * QUAD + x);
        if (JLN_NO_TRACK(t))
            return 0;
        if ((s->track_held & (1u << t)) || played_lately(c, t, -1))   /* a pad that is down, or a track that plays: RED, as Launchpad 95's playing note */
            return JLST_COLOR_TRACK_PLAYING;
        return t == c->n->track ? JLST_COLOR_TRACK_CURRENT : JLST_COLOR_TRACK_IDLE;
    } else {
        struct jln_pad p;
        jln_key(c->n, c->scale, i, &p);
        if (p.note < 0)
            return 0;
        if (s->key_note[i] >= 0 || played_lately(c, c->n->track, p.note))   /* a key that is down, or a pitch the track plays (every key of that pitch) */
            return JLST_COLOR_TRACK_PLAYING;
        return p.note == s->note ? JLST_COLOR_HEAD : jln_color(&p, 0);
    }
}

/* a loop pad: the page with the playhead PURPLE, a page in the view GREEN, a page inside the loop GREEN_THIRD (every page when there is no loop), outside it dark */
static uint8_t loop_colour(const struct jlst *s, const struct jlst_ctx *c, unsigned i)
{
    int ph;
    if (i >= loop_pages(s))
        return 0;
    if (s->refuse_on && (i == s->refuse_a || i == s->refuse_b) && (uint32_t)(c->now_ms - s->refuse_ms) < JLST_REFUSE_MS)
        return JLST_COLOR_TRACK_PLAYING;   /* a refused range: its two pads flash RED */
    ph = playhead(s, c->now_ms);
    if (ph >= 0 && (unsigned)ph / 16u == i)
        return JLST_COLOR_PAGE_PLAY;
    if (i == s->first_page || i == s->first_page + 1u)
        return JLST_COLOR_PAGE_ON;
    return !s->loop_mask || (s->loop_mask >> i & 1u) ? JLST_COLOR_PAGE_LOOP : 0;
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
