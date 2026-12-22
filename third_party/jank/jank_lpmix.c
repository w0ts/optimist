/* SPDX-License-Identifier: GPL-3.0-only */
/* The Launchpad's mixer screen (jank_lpmix.h). */
#include <stddef.h>
#include "jank_lpmix.h"
#include "jank_lpstr.h"

#define PAD_ROWS 8u
#define PAN_CENTRE_LOW 3u              /* the centre pair of the pan's 8 positions */
#define PAN_CENTRE_HIGH 4u
#define PAN_CENTRE_A 63u               /* Launchpad 95's _send_value_pan: 63 and 64 are the centre */
#define PAN_CENTRE_B 64u
#define OVERVIEW_LAST_VALUE_ROW 4u     /* the overview's rows from the top: 0 volume .. 4 chorus (the views), 5 mute, 6 solo, 7 nothing */
#define OVERVIEW_MUTE_ROW 5u
#define OVERVIEW_SOLO_ROW 6u
#define MUTE_SOLO_ROWS 6u              /* the mute / solo / cue screen: the lower six pad rows, from the top mute 1-8, 9-16, solo 1-8, 9-16, cue 1-8, 9-16 */

/* Launchpad 95's value maps (SubSelectorComponent.py), its 0..1 values on the Digitone's 0..127. Volume: 0 and the dB steps -42 -24 -18 -12 -6 0 +6 through its level_to_value
 * (0.1424 0.3066 0.40 0.55 0.70 0.85 1.0); the sends: SEND_VALUE_MAP; pan: PAN_VALUE_MAP (-1 -0.63 -0.32 0 0 0.32 0.63 1) as 0..127, the two middle pads the centre (64). The
 * Digitone's own curves are not measured: these are Launchpad 95's steps taken as fractions of its range. */
static const uint8_t MAP[3][PAD_ROWS] = {{0, 18, 39, 51, 70, 89, 108, 127},    /* volume */
                                          {0, 23, 43, 64, 64, 84, 104, 127},   /* pan */
                                          {0, 13, 21, 30, 44, 70, 98, 127}};   /* the sends */
#define PAN_MAP MAP[JLMX_PAN]
/* a fader view's field in struct jdl_mix_track, which is also its MIXER SET parameter (enum jdl_mix_param): the volume view is the track LEVEL, the Digitone's mixer
 * fader (owner 2026-11-25), not the sound's VOL; the others are their own */
static const uint8_t FIELD[JLMX_MUTE] = {JDL_MIX_LEVEL, JDL_MIX_PAN, JDL_MIX_DEL, JDL_MIX_REV, JDL_MIX_CHR};
_Static_assert(offsetof(struct jdl_mix_track, level) == JDL_MIX_LEVEL && offsetof(struct jdl_mix_track, pan) == JDL_MIX_PAN &&
               offsetof(struct jdl_mix_track, chr) == JDL_MIX_CHR, "jdl_mix_track: a field's place is its parameter");
/* a fader view's colours (the owner's picks): [0] the fader's own, [1] its third (the fader's empty part, its scene button while the view is not shown) */
static const uint8_t VIEW_COLOUR[2][JLMX_MUTE] = {{JLMX_COLOR_VOL, JLMX_COLOR_PAN, JLMX_COLOR_SEND, JLMX_COLOR_SEND, JLMX_COLOR_SEND},
                                                 {JLMX_COLOR_VOL_DIM, JLMX_COLOR_PAN_DIM, JLMX_COLOR_SEND_DIM, JLMX_COLOR_SEND_DIM, JLMX_COLOR_SEND_DIM}};
/* Launchpad 95's slow faders (Settings.py TDC_MAP, in ms): how long a sweep of the whole range takes, by the time the pad was held (0 .. 2 s in ten steps) */
static const uint8_t SWEEP_QS[JLMX_HOLD_STEPS] = {0, 3, 6, 12, 20, 32, 48, 68, 100, 160};   /* in quarter seconds: 0, 750 ms .. 40 s */
/* ... and a held pad's colours (SkinMK2.py Device.ColorSteps, ColorsMK2.py: RED AMBER YELLOW GREEN MINT LIGHT_BLUE BLUE PINK PURPLE WHITE) */
static const uint8_t HOLD_COLOUR[JLMX_HOLD_STEPS] = {5, 9, 13, 21, 29, 37, 45, 53, 48, 3};
#define FULL_RANGE 127u

void jlmx_init(struct jlmx *s)
{
    memset(s, 0, sizeof *s);
    s->view = JLMX_OVERVIEW;
    s->cue_tap_track = JLMX_NO_CUE_TAP;
#if JLAPP_UNIT_RT
    s->tracks = JLN_TRACKS;
#endif
}

/* the value a fader view shows for a track, in place */
static uint8_t *value_ref(const struct jdl_mix_track *t, uint8_t view) { return (uint8_t *)t + FIELD[view]; }
static uint8_t value_of(const struct jdl_mix_track *t, uint8_t view) { return *value_ref(t, view); }

/* a pad held when the screen changes does nothing at its release (Launchpad 95: _end_timed_press when the column is remapped) */
static void drop_holds(struct jlmx *s) { memset(s->hold, 0, sizeof s->hold); }

void jlmx_on_mixer(struct jlmx *s, const struct jdl_mixer *m, uint32_t now_ms)
{
    if (s->have && s->held && (uint32_t)(now_ms - s->hold_ms) < JLMX_HOLD_MS)
        return;                        /* a reading from before the press was applied */
    s->held = 0;
    s->m = *m;
    s->have = 1;
    s->masks = 1;
    for (unsigned i = 0; i < JLMX_SLIDES; i++) {   /* a slide's fader shows where the slide is, unless the Digitone moved it off the path (its knob): then the slide ends */
        struct jlmx_slide *sl = &s->slide[i];
        uint8_t r, lo, hi;
        if (!sl->on)
            continue;
        r = value_of(&s->m.t[sl->track], sl->view);
        lo = sl->from < sl->sent ? sl->from : sl->sent;
        hi = sl->from < sl->sent ? sl->sent : sl->from;
        if (r + 1u < lo || r > hi + 1u)
            sl->on = 0;                /* (a reading a few steps old is still on the path: the slide goes on) */
        else
            *value_ref(&s->m.t[sl->track], sl->view) = sl->sent;
    }
}

static void toggle_mask(struct jlmx *s, unsigned track, int solo, struct jlmx_write *w);

void jlmx_set_masks(struct jlmx *s, uint32_t mute, uint32_t solo, uint32_t now_ms)
{
    (void)now_ms;                      /* (no hold: a unit that says its masks itself applies a write at once, so its word is never older than a press) */
    s->held = 0;
    s->m.mute = mute;
    s->m.solo = solo;
    s->masks = 1;
}

int jlmx_muted(const struct jlmx *s, unsigned track) { return s->masks && track < 32u && ((s->m.mute >> track) & 1u); }
int jlmx_soloed(const struct jlmx *s, unsigned track) { return s->masks && track < 32u && ((s->m.solo >> track) & 1u); }

int jlmx_toggle(struct jlmx *s, unsigned track, int solo, uint32_t now_ms, struct jlmx_write *w)
{
    if (!s->masks || track >= 16u || JLN_NO_TRACK_OF(s, track) || (solo && s->no_solo))   /* (a Digitone is never soloed from here: jlmx_set_no_solo) */
        return 0;
    memset(w, 0, sizeof *w);
    toggle_mask(s, track, solo, w);
    s->held = 1;
    s->hold_ms = now_ms;
    return 1;
}

int jlmx_scene(struct jlmx *s, uint8_t idx)
{
    if (idx >= JLMX_VIEWS)
        return 0;
    s->view = idx;
    drop_holds(s);
    return 1;
}

void jlmx_overview(struct jlmx *s)
{
    s->view = JLMX_OVERVIEW;
    drop_holds(s);
}

int jlmx_bank_step(struct jlmx *s, int dir)
{
    unsigned b = (unsigned)(s->bank + dir);   /* (below the first: past the last) */
    if (!dir || b >= JLMX_BANKS)
        return 0;
    s->bank = (uint8_t)b;
    drop_holds(s);
    return 1;
}

/* a pad row counted from the top (0 the top one), as Launchpad 95 counts them */
static unsigned row_from_top(uint8_t y) { return PAD_ROWS - 1u - y; }

int jlmx_open(struct jlmx *s, uint8_t y)
{
    unsigned r = row_from_top(y);
    if (s->view != JLMX_OVERVIEW || y >= PAD_ROWS || r > OVERVIEW_LAST_VALUE_ROW)
        return 0;
    s->view = (uint8_t)r;              /* the rows are in the scene buttons' order: volume, pan, delay, reverb, chorus */
    drop_holds(s);
    return 1;
}

/* a fader view's steps (the three sends share theirs) */
static const uint8_t *map_of(uint8_t view) { return MAP[view < JLMX_DEL ? view : JLMX_DEL]; }

/* Launchpad 95's PreciseButtonSliderElement._send_value_volume: nothing is lit for 0, else the pads up to the first step the value does not pass */
static int volume_lit(const uint8_t *map, uint8_t v, unsigned row)
{
    if (v == 0)
        return 0;
    for (unsigned i = 0; i < PAD_ROWS; i++)
        if (v <= map[i])
            return row <= i;
    return 1;                          /* above the top step (a value past 127): the whole fader */
}

/* ... and _send_value_pan: the centre pair for 63 / 64, else a bar from the centre pair out to the value */
static int pan_lit(uint8_t v, unsigned row)
{
    if (v == PAN_CENTRE_A || v == PAN_CENTRE_B)
        return row == PAN_CENTRE_LOW || row == PAN_CENTRE_HIGH;
    if (v < PAN_CENTRE_A)
        return row <= PAN_CENTRE_LOW && PAN_MAP[row] >= v;
    return row >= PAN_CENTRE_HIGH && PAN_MAP[row] <= v;
}

/* The mute / solo screen (owner 2026-11-24: "make them on/off buttons for 16 tracks, both solo and mute, 4 rows"): both scene buttons 6 and 7 show it. The lower four pad rows
 * (y 3 .. 0), as the Digitone's trig keys lie, tracks 1-8 above 9-16: y 3 mute 1-8, y 2 mute 9-16, y 1 solo 1-8, y 0 solo 9-16. Whatever the bank. */
static int is_mute_solo(uint8_t view) { return view == JLMX_MUTE || view == JLMX_SOLO || view == JLMX_CUE_VIEW; }

/* the pair of rows a row of the screen is in: 0 mute, 1 solo, 2 cue (y 5 4 / 3 2 / 1 0) */
static unsigned msc_group(uint8_t y) { return (MUTE_SOLO_ROWS - 1u - y) / 2u; }

static unsigned mute_solo_track(uint8_t y, uint8_t x) { return (y & 1u ? 0u : JLMX_COLUMNS) + x; }

/* mute or solo of a track toggled: the whole new mask (the mute / solo screen, or the overview's mute / solo row) */
static void toggle_mask(struct jlmx *s, unsigned track, int solo, struct jlmx_write *w)
{
    uint32_t *mask = solo ? &s->m.solo : &s->m.mute;
    *mask ^= 1u << track;
    w->kind = JLMX_WRITE_MASK;
    w->which = solo ? 1u : 0u;
    w->mask = (uint16_t)*mask;
}

int jlmx_press(struct jlmx *s, uint8_t x, uint8_t y, uint32_t now_ms, struct jlmx_write *w)
{
    unsigned track = s->bank * JLMX_COLUMNS + x;
    if (!s->have || x >= JLMX_COLUMNS || y >= PAD_ROWS || JLN_NO_TRACK_OF(s, is_mute_solo(s->view) ? mute_solo_track(y, x) : track))   /* (a pad past the unit's last track: nothing) */
        return 0;
    memset(w, 0, sizeof *w);
    if (s->view == JLMX_OVERVIEW) {
        unsigned r = row_from_top(y);
        if (r != OVERVIEW_MUTE_ROW && (r != OVERVIEW_SOLO_ROW || s->cue_unit || s->no_solo))
            return 0;                  /* the value rows open a view (jlmx_open); the last row has no job; the solo row cues on a Digitone with the cue, and never solos a Digitone (jlmx_solo_cue_press) */
        toggle_mask(s, track, r == OVERVIEW_SOLO_ROW, w);
    } else if (is_mute_solo(s->view)) {
        if (y >= MUTE_SOLO_ROWS || msc_group(y) == 2u || (msc_group(y) == 1u && (s->cue_unit || s->no_solo)))
            return 0;                  /* the screen is the lower six pad rows, the rest is dark; the cue rows are jlmx_cue_press's, the solo rows jlmx_solo_cue_press's on a Digitone with the cue (and on a Digitone at all) */
        toggle_mask(s, mute_solo_track(y, x), msc_group(y) == 1u, w);
    } else {                           /* a fader pad: held until its release (jlmx_release) */
        s->hold[x] = (struct jlmx_held){1, y, (uint8_t)track, s->view, now_ms};
        return 0;
    }
    s->held = 1;
    s->hold_ms = now_ms;
    return 1;
}

unsigned jlmx_pad_track(const struct jlmx *s, uint8_t x, uint8_t y)
{
    return is_mute_solo(s->view) ? mute_solo_track(y, x) : s->bank * JLMX_COLUMNS + x;
}

int jlmx_cued(const struct jlmx *s, unsigned track) { return track < JLN_TRACKS_OF(s) && (s->cue >> track) & 1u; }

int jlmx_cue_press(struct jlmx *s, uint8_t x, uint8_t y, uint32_t now_ms, struct jlmx_write *w)
{
    unsigned track = jlmx_pad_track(s, x, y);
    int overview_row = s->view == JLMX_OVERVIEW && y == JLMX_CUE_ROW;
    int screen_row = is_mute_solo(s->view) && y < MUTE_SOLO_ROWS && msc_group(y) == 2u;
    if (x >= JLMX_COLUMNS || !(overview_row || screen_row) || JLN_NO_TRACK_OF(s, track))
        return 0;
    if (s->cue_tap_track != track || (uint32_t)(now_ms - s->cue_tap_ms) >= JLMX_CUE_TAP_MS) {   /* the first tap (or a slow one): only remembered */
        s->cue_tap_track = (uint8_t)track;
        s->cue_tap_ms = now_ms;
        return 0;
    }
    s->cue_tap_track = JLMX_NO_CUE_TAP;   /* a third tap starts afresh */
    return jlmx_cue_toggle(s, track, now_ms, w);
}

int jlmx_cue_toggle(struct jlmx *s, unsigned track, uint32_t now_ms, struct jlmx_write *w)
{
    if (JLN_NO_TRACK_OF(s, track) || track >= 16u)
        return 0;
    if (s->cue_unit && s->cue_single)  /* a Digitone that cues one track: the cued one off, else this one alone */
        s->cue = jlmx_cued(s, track) ? 0u : 1u << track;
    else                               /* several tracks (the Digitone's multi-track cue, or the local cue): this one in or out */
        s->cue ^= 1u << track;
    if (s->cue_unit) {
        s->cue_mode = s->cue ? (s->cue_mode ? s->cue_mode : (uint8_t)JDL_CUE_DIM) : (uint8_t)JDL_CUE_OFF;   /* (a mode the Digitone's panel set stays while tracks are added) */
        s->cue_held = 1;
        s->cue_hold_ms = now_ms;
    }
    memset(w, 0, sizeof *w);
    w->kind = JLMX_WRITE_CUE;
    w->mask = (uint16_t)s->cue;
    w->value = !w->mask ? (uint8_t)JDL_CUE_OFF : s->cue_unit ? s->cue_mode : (uint8_t)JDL_CUE_DIM;
    return 1;
}

void jlmx_set_cue_single(struct jlmx *s, int single) { s->cue_single = single != 0; }

int jlmx_solo_cue_press(struct jlmx *s, uint8_t x, uint8_t y, uint32_t now_ms, struct jlmx_write *w)
{
    int overview_row = s->view == JLMX_OVERVIEW && y < PAD_ROWS && row_from_top(y) == OVERVIEW_SOLO_ROW;
    int screen_row = is_mute_solo(s->view) && y < MUTE_SOLO_ROWS && msc_group(y) == 1u;
    if (!(s->cue_unit || s->no_solo) || x >= JLMX_COLUMNS || !(overview_row || screen_row) || JLN_NO_TRACK_OF(s, jlmx_pad_track(s, x, y)))
        return JLMX_SOLO_CUE_NONE;
    if (!s->cue_unit)                  /* a Digitone whose cue is not there (no protocol 14 status, or its cue stream lost): nothing, never a solo (the User 2026-12-22) */
        return JLMX_SOLO_CUE_NOT_READY;
    return jlmx_cue_toggle(s, jlmx_pad_track(s, x, y), now_ms, w) ? JLMX_SOLO_CUE_WRITE : JLMX_SOLO_CUE_NONE;
}

void jlmx_set_no_solo(struct jlmx *s, int no_solo) { s->no_solo = no_solo != 0; }

void jlmx_set_cue_unit(struct jlmx *s, uint8_t mode, uint16_t mask, uint32_t now_ms, int ack)
{
    if (!s->cue_unit) {                /* the first word of the Digitone's: from here its cue is the truth */
        s->cue_unit = 1;
        s->cue_held = 0;
    }
    if (ack)
        s->cue_held = 0;
    else if (s->cue_held && (uint32_t)(now_ms - s->cue_hold_ms) < JLMX_CUE_HOLD_MS)
        return;
    s->cue_held = 0;
    s->cue = mask;
    s->cue_mode = mode;
}

void jlmx_cue_unit_off(struct jlmx *s) { s->cue_unit = 0; }

static void value_write(struct jlmx *s, uint8_t track, uint8_t view, uint8_t v, struct jlmx_write *w)
{
    *value_ref(&s->m.t[track], view) = v;
    memset(w, 0, sizeof *w);
    w->kind = JLMX_WRITE_VALUE;
    w->track = track;
    w->param = FIELD[view];
    w->value = v;
}

/* where a slide is at now: 127 every sweep_ms from start_ms, never past its target */
static uint8_t slide_at(const struct jlmx_slide *sl, uint32_t now_ms)
{
    uint64_t moved = (uint64_t)(uint32_t)(now_ms - sl->start_ms) * FULL_RANGE / sl->sweep_ms;
    if (sl->from < sl->target)
        return moved >= (uint64_t)(sl->target - sl->from) ? sl->target : (uint8_t)(sl->from + moved);
    return moved >= (uint64_t)(sl->from - sl->target) ? sl->target : (uint8_t)(sl->from - moved);
}

/* the slide of this track and fader (it is replaced), else a free one, else the oldest */
static struct jlmx_slide *slide_for(struct jlmx *s, uint8_t track, uint8_t view)
{
    struct jlmx_slide *free_one = NULL, *oldest = &s->slide[0];
    for (unsigned i = 0; i < JLMX_SLIDES; i++) {
        struct jlmx_slide *sl = &s->slide[i];
        if (sl->on && sl->track == track && sl->view == view)
            return sl;
        if (!sl->on && !free_one)
            free_one = sl;
        if (sl->serial < oldest->serial)
            oldest = sl;
    }
    return free_one ? free_one : oldest;
}

/* a slide that has arrived: done, and the Digitone's older readings are kept off the fader a moment (as after a press) */
static void slide_done(struct jlmx *s, struct jlmx_slide *sl, uint32_t now_ms)
{
    sl->on = 0;
    s->held = 1;
    s->hold_ms = now_ms;
}

int jlmx_release(struct jlmx *s, uint8_t x, uint8_t y, uint32_t now_ms, struct jlmx_write *w)
{
    struct jlmx_held h;
    struct jlmx_slide *sl;
    uint32_t held_ms;
    uint8_t target, step;
    if (x >= JLMX_COLUMNS || !s->hold[x].on || s->hold[x].y != y)
        return 0;
    h = s->hold[x];
    s->hold[x].on = 0;
    held_ms = now_ms - h.ms;
    step = held_ms >= JLMX_HOLD_STEP_MS * JLMX_HOLD_STEPS ? JLMX_HOLD_STEPS - 1u : (uint8_t)(held_ms * (JLMX_HOLD_STEPS - 1u) / (JLMX_HOLD_STEP_MS * JLMX_HOLD_STEPS));
    target = map_of(h.view)[h.y];      /* the pad's step: the lowest sets 0 and darkens the fader, as Launchpad 95 does */
    sl = slide_for(s, h.track, h.view);
    if (sl->on && sl->track == h.track && sl->view == h.view)
        sl->on = 0;                    /* a new press on the same fader replaces its slide */
    if (!SWEEP_QS[step]) {             /* a tap: there at once */
        value_write(s, h.track, h.view, target, w);
        s->held = 1;
        s->hold_ms = now_ms;
        return 1;
    }
    *sl = (struct jlmx_slide){1, h.track, h.view, value_of(&s->m.t[h.track], h.view), target, 0, now_ms - JLMX_SLIDE_FIRST_MS, SWEEP_QS[step] * 250u, ++s->slide_serial};
    sl->sent = slide_at(sl, now_ms);
    value_write(s, h.track, h.view, sl->sent, w);
    if (sl->sent == target)
        slide_done(s, sl, now_ms);
    return 1;
}

size_t jlmx_slides(struct jlmx *s, uint32_t now_ms, struct jlmx_write *w, size_t max)
{
    size_t n = 0;
    if ((uint32_t)(now_ms - s->tick_ms) < JLMX_SLIDE_TICK_MS)
        return 0;
    s->tick_ms = now_ms;
    for (unsigned i = 0; i < JLMX_SLIDES && n < max; i++) {
        struct jlmx_slide *sl = &s->slide[i];
        uint8_t v;
        if (!sl->on)
            continue;
        v = slide_at(sl, now_ms);
        if (v == sl->sent)
            continue;                  /* a slow slide: not a whole step yet */
        sl->sent = v;
        value_write(s, sl->track, sl->view, v, &w[n++]);
        if (v == sl->target)
            slide_done(s, sl, now_ms);
    }
    return n;
}

void jlmx_stop_slides(struct jlmx *s)
{
    memset(s->slide, 0, sizeof s->slide);
    drop_holds(s);
}

/* a track's mute or solo pad: green unmuted, its third muted; blue soloed, its third not */
static uint8_t mute_solo_colour(const struct jlmx *s, unsigned track, int solo)
{
    if (solo && s->cue_unit && jlmx_cued(s, track))   /* the solo pads cue (the Digitone has the track cue): the cue's purple, full when cued */
        return JLMX_COLOR_SOLO_CUE;
    if (solo && s->no_solo && (s->m.solo >> track) & 1u)   /* a Digitone's track soloed on its own panel: the old blue, read only (a press cues, never unsolos) */
        return JLMX_COLOR_SOLO;
    if (solo && s->cue_unit)
        return JLMX_COLOR_SOLO_NOCUE;
    if (solo && s->no_solo)            /* a Digitone without its cue now: the pad does nothing (CUE NOT READY), dark */
        return 0;
    if (solo)
        return (s->m.solo >> track) & 1u ? JLMX_COLOR_SOLO : JLMX_COLOR_NOSOLO;
    return (s->m.mute >> track) & 1u ? JLMX_COLOR_MUTED : JLMX_COLOR_UNMUTED;
}

static uint8_t column_colour(const struct jlmx *s, unsigned track, unsigned row, uint32_t now_ms)
{
    const struct jlmx_held *h = &s->hold[track % JLMX_COLUMNS];
    unsigned r = row_from_top((uint8_t)row);
    int lit;
    if (is_mute_solo(s->view)) {
        unsigned of = mute_solo_track((uint8_t)row, (uint8_t)(track % JLMX_COLUMNS));
        if (row >= MUTE_SOLO_ROWS || JLN_NO_TRACK_OF(s, of))
            return 0;                  /* (past the unit's last track: dark) */
        if (msc_group((uint8_t)row) == 2u)
            return jlmx_cued(s, of) ? JLMX_COLOR_CUE : JLMX_COLOR_NOCUE;
        return mute_solo_colour(s, of, msc_group((uint8_t)row) == 1u);
    }
    if (JLN_NO_TRACK_OF(s, track))
        return 0;
    if (s->view == JLMX_OVERVIEW) {    /* a value row opens its fader screen, in that fader's colour (Launchpad 95: Mixer.Volume / Pan / Sends, all MINT); then mute, solo */
        if (r <= OVERVIEW_LAST_VALUE_ROW)
            return VIEW_COLOUR[0][r];
        if (row == JLMX_CUE_ROW)
            return jlmx_cued(s, track) ? JLMX_COLOR_CUE : JLMX_COLOR_NOCUE;
        return r == OVERVIEW_MUTE_ROW || r == OVERVIEW_SOLO_ROW ? mute_solo_colour(s, track, r == OVERVIEW_SOLO_ROW) : 0;
    }
    if (h->on && h->track == track && h->view == s->view && h->y == row) {   /* the held pad: its hold colour, one more every JLMX_HOLD_STEP_MS */
        uint32_t step = (uint32_t)(now_ms - h->ms) / JLMX_HOLD_STEP_MS;
        return HOLD_COLOUR[step < JLMX_HOLD_STEPS ? step : JLMX_HOLD_STEPS - 1u];
    }
    lit = s->view == JLMX_PAN ? pan_lit(value_of(&s->m.t[track], s->view), row) : volume_lit(map_of(s->view), value_of(&s->m.t[track], s->view), row);
    return VIEW_COLOUR[!lit][s->view];   /* the fader's empty part in its dim colour (owner 2026-11-25), as its scene button off */
}

void jlmx_frame(const struct jlmx *s, uint32_t now_ms, struct jlx_frame *f)
{
    for (uint8_t x = 0; x < JLMX_COLUMNS; x++)
        for (uint8_t y = 0; y < PAD_ROWS; y++)
            f->led[JLX_PAD0 + y * 8u + x].color = s->have ? column_colour(s, s->bank * JLMX_COLUMNS + x, y, now_ms) : 0;
}

uint8_t jlmx_scene_colour(const struct jlmx *s, uint8_t idx)
{
    int on = s->view == idx;
    if (idx <= JLMX_CHR)
        return on ? (idx >= JLMX_DEL ? JLMX_COLOR_SEND_ON : VIEW_COLOUR[0][idx]) : VIEW_COLOUR[1][idx];   /* its fader's colour, full or third; the sends: the owner's own pair */
    on = is_mute_solo(s->view);        /* scene buttons 6, 7 and 8 are the same screen: all bright while it is shown */
    if (idx == JLMX_CUE_VIEW)
        return on ? JLMX_COLOR_CUE : JLMX_COLOR_NOCUE;
    if (idx == JLMX_MUTE)
        return on ? JLMX_COLOR_UNMUTED : JLMX_COLOR_MUTED;
    if (idx == JLMX_SOLO && (s->cue_unit || s->no_solo))   /* (its pads cue, or on a Digitone do nothing until its cue is there: the cue's purple; the button opens the screen) */
        return on ? JLMX_COLOR_SOLO_CUE : JLMX_COLOR_SOLO_NOCUE;
    if (idx == JLMX_SOLO)
        return on ? JLMX_COLOR_SOLO : JLMX_COLOR_NOSOLO;
    return 0;
}
