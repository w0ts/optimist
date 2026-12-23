/* SPDX-License-Identifier: GPL-3.0-only */
/* Launchpad X -> Digitone II, Note mode (jank_lpapp.h). */
#include "jank_lpapp.h"
#include "jank_lpstr.h"
#include "jank_lpapp_int.h"
#if JLAPP_UNIT_RT                      /* the unit's scale list (struct jls_table) */
#define SCALES_COUNT(a) ((unsigned)(a)->unit->scales->count)
#define SCALE_GET(a, i) ((a)->unit->scales->get(i))
#define SCALE_INDEX_OF(a, s) ((a)->unit->scales->index_of(s))
#define SCALE_AT(a, which) ((unsigned)(a)->unit->scales->which)   /* major, minor, minor_pentatonic ... */
#else                                  /* the unit's jank_lpscales.h */
#include "jank_lpscales.h"
#define SCALES_COUNT(a) jls_count()
#define SCALE_GET(a, i) jls_get(i)
#define SCALE_INDEX_OF(a, s) jls_index_of(s)
#define SCALE_AT_major JLS_MAJOR
#define SCALE_AT_minor JLS_MINOR
#define SCALE_AT_minor_pentatonic JLS_MINOR_PENTATONIC
#define SCALE_AT_major_pentatonic JLS_MAJOR_PENTATONIC
#define SCALE_AT_melodic_minor JLS_MELODIC_MINOR
#define SCALE_AT_harmonic_minor JLS_HARMONIC_MINOR
#define SCALE_AT(a, which) SCALE_AT_##which
#endif

#define BUTTON_UP 0u                   /* the top buttons, left to right */
#define BUTTON_DOWN 1u
#define BUTTON_LEFT 2u
#define BUTTON_RIGHT 3u
#define BUTTON_NOTE 5u
#define WHY_EVERY_MS 2000u             /* "why the pads do not play" is said at most this often */
#define QUADRANT 4u                    /* the step modes' lower quadrants are 4 x 4 */
#define FIXED_VEL(a) ((JLAPP_FIXED_VEL && (a)->fixed_vel) || (!JLX_ONLY_X && (a)->no_vel))   /* jank_lpunit.h: a unit without the switch, with the X alone, has none */
#if JLAPP_UNIT_RT
#define TRANSPORT_LIT(a) (JLU_CLIPS(a) ? (a)->transport : jltr_lit(&(a)->tr, (a)->live_state == JDL_LIVE))
#elif JLAPP_CLIPS
#define TRANSPORT_LIT(a) ((a)->transport)   /* scene 5's light: another unit's own transport runs */
#else
#define TRANSPORT_LIT(a) jltr_lit(&(a)->tr, (a)->live_state == JDL_LIVE)   /* ... the Digitone's while it leads, else Jank's session */
#endif

#if JLAPP_HAS_DN2                      /* jank's devices (jank_lpapp.h) */
enum jlapp_role jlapp_role_from_name(const char *product)
{
    if (!product)
        return JLAPP_OTHER;
    if (jlx_model_find(product))       /* any of the Launchpads jank drives (core/jank_lpx.h) */
        return JLAPP_LPX;
    if (jlx_has(product, "Digitone"))
        return JLAPP_DN2;
    return JLAPP_OTHER;
}

unsigned jlapp_midi_interface_index(enum jlapp_role r) { return r == JLAPP_LPX ? 1u : 0u; }
#endif

#if JLAPP_UNIT_RT
/* the Session page's hooks, the unit's (jank_lpapp_int.h) */
void jlapp_page_init(struct jlapp *a)
{
    if (JLU_CLIPS(a))
        jlapp_clips_init(a);
    else
        jlapp_pats_init(a);
}

void jlapp_page_open(struct jlapp *a, int live)
{
    if (JLU_CLIPS(a))
        jlapp_clips_open(a, live);
    else
        jlapp_pats_open(a, live);
}

size_t jlapp_session_pad(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max)
{
    return JLU_CLIPS(a) ? jlapp_clips_pad(a, ev, out, max) : jlapp_pats_pad(a, ev, out, max);
}

void jlapp_page_frame(const struct jlapp *a, struct jlx_frame *f)
{
    if (JLU_CLIPS(a))
        jlapp_clips_frame(a, f);
    else
        jlapp_pats_frame(a, f);
}

void jlapp_init(struct jlapp *a, const struct jlunit *unit, const struct jln_scale *scale)
#else
void jlapp_init(struct jlapp *a, const struct jln_scale *scale)
#endif
{
    memset(a, 0, sizeof *a);
    jln_init(&a->n);
#if JLAPP_UNIT_RT
    a->unit = unit;
    a->n.tracks = unit->tracks;
#endif
    a->scale = scale;
    a->minor_idx = (uint8_t)SCALE_AT(a, minor);
    a->play_ok = 1;
    a->chord_add = 1;
    a->step_mute_ok = 1;
    a->grid_ok = 1;
    a->grid = JLAPP_GRID_OTHER;        /* not known until the unit says (a Digitone's GRID read): the first press goes to 1/16 */
    a->step_kind = JLST_MELODIC;
    jlst_init(&a->step, JLST_MELODIC);
    jlmx_init(&a->mix);
#if JLAPP_UNIT_RT
    a->mix.tracks = unit->tracks;
#endif
    jlmx_set_no_solo(&a->mix, JLAPP_HAS_DN2 && !JLU_CLIPS(a));   /* the Digitone (the patterns unit) is never soloed from here (the User 2026-12-22); the FM-1 keeps its solo */
    a->mix_writes = 1;
    a->record_ok = 1;
    a->dn2_present = 1;
    jlapp_page_init(a);
#if JLAPP_HAS_DN2
    jltr_init(&a->tr);
#endif
    for (uint32_t i = 0; i < JLAPP_PADS; i++)
        a->held[i].note = -1;
}

static void say_chart_page(struct jlapp *a) { jlapp_say(a, "COLOURS %u-%u", (unsigned)a->palette_page * 64u, (unsigned)a->palette_page * 64u + 63u); }

static void lapp_sync_step_kind(struct jlapp *a);

void jlapp_tick(struct jlapp *a, uint32_t now_ms)
{
    a->now_ms = now_ms;
    lapp_sync_step_kind(a);                 /* (the layout's step mode is the current track's, however the track changed) */
    if (a->sess_down && (uint32_t)(now_ms - a->sess_down_ms) >= JLAPP_SESSION_HOLD_MS) {   /* Session held: the colour chart (jank_lpapp.h), on its first page, while it is still down */
        a->sess_down = 0;
        a->palette_prev = a->mode;     /* it goes back to the mode it came from (the Session page too) */
        a->palette_page = 0;
        a->mode = JLAPP_MODE_PALETTE;
        say_chart_page(a);
    }
}

void jlapp_set_live(struct jlapp *a, int state, int play_ok, int read_ok)
{
    int was_live = a->live_state == JDL_LIVE;
    a->live_state = (uint8_t)state;
    if (state == (int)JDL_LIVE && !was_live && a->mode == JLAPP_MODE_SESSION)
        jlapp_page_open(a, 1);         /* live control is back on the Session page: everything is read again */
    if (state != (int)JDL_LIVE && was_live) {
        jlapp_page_open(a, 0);         /* what the page showed may not be true any more */
#if JLAPP_HAS_DN2
        jltr_lost(&a->tr);             /* TRANSPORT must answer again */
#endif
    }
    if (state != (int)JDL_LIVE) {
        a->grid_have = 0;              /* the division is read again when live control is back */
        a->grid_req = a->n.track;
    }
    if (state != (int)JDL_LIVE)
        a->dn2_seen = 0;               /* the next reading after live control is back is a first one again */
    a->play_ok = play_ok != 0;
    a->push = state == (int)JDL_LIVE;
    a->can_play = a->push && play_ok;
    a->read_ok = read_ok != 0;
}

/* ---- the messages: upper case, 7-bit, at most JLAPP_MSG_MAX - 1 characters; the newest replaces one nobody has taken. The format knows %s and %u, all the core uses: no
 * C library, and the compiler's own varargs (owner 2026-11-26: the FM-1 has no <stdio.h> or <stdarg.h>) ---- */

void jlapp_say(struct jlapp *a, const char *fmt, ...)
{
    __builtin_va_list ap;
    char num[10];
    size_t i = 0;
    __builtin_va_start(ap, fmt);
    for (; *fmt; fmt++) {
        const char *s = fmt;
        size_t n = 1;
        if (*fmt == '%' && fmt[1] == 's') {
            s = __builtin_va_arg(ap, const char *);
            n = (size_t)-1;            /* to its end */
            fmt++;
        } else if (*fmt == '%' && fmt[1] == 'u') {
            unsigned v = __builtin_va_arg(ap, unsigned);
            char *d = num + sizeof num;
            do
                *--d = (char)('0' + v % 10u);
            while (v /= 10u);
            s = d;
            n = (size_t)(num + sizeof num - d);
            fmt++;
        }
        for (; n && *s && i < JLAPP_MSG_MAX - 1u; n--, s++) {
            char c = *s >= 'a' && *s <= 'z' ? (char)(*s - 'a' + 'A') : *s;
            a->msg[i++] = c >= ' ' && c <= '~' ? c : '?';
        }
    }
    __builtin_va_end(ap);
    a->msg[i] = 0;
    a->msg_new = 1;
}

size_t jlapp_take_message(struct jlapp *a, char *out, size_t cap)
{
    size_t n = 0;
    if (!a->msg_new || !cap)
        return 0;
    for (; a->msg[n] && n + 1u < cap; n++)
        out[n] = a->msg[n];
    out[n] = 0;
    a->msg_new = 0;
    return n;
}

static const char *const NOTE_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

static void say_on(struct jlapp *a, const char *what, int on) { jlapp_say(a, "%s %s", what, on ? "ON" : "OFF"); }

/* 1 when a "why not" message may be said now (at most every WHY_EVERY_MS), and the clock for the next one starts */
static int why_due(struct jlapp *a)
{
    if (a->why_on && (uint32_t)(a->now_ms - a->why_ms) < WHY_EVERY_MS)
        return 0;
    a->why_on = 1;
    a->why_ms = a->now_ms;
    return 1;
}

/* a press that cannot play says why (at most every WHY_EVERY_MS): the pads never fall back to MIDI */
void jlapp_say_why_not(struct jlapp *a)
{
    if (!why_due(a))
        return;
    if (a->live_state == JDL_REMOTE_OFF)
        jlapp_say(a, "REMOTE CONTROL OFF");
    else if (a->live_state == JDL_NO_LIVE)
        jlapp_say(a, "NO LIVE CONTROL");
    else if (a->live_state == JDL_LIVE && !a->play_ok)
        jlapp_say(a, "DN2 HAS NO PLAY");
    else
        jlapp_say(a, "DN2 NOT READY");
}

/* ---- pads ---- */

/* another pad that is down holds the same note on the same track */
static int held_elsewhere(const struct jlapp *a, uint32_t pad, const struct jlapp_held *h)
{
    for (uint32_t i = 0; i < JLAPP_PADS; i++)
        if (i != pad && a->held[i].note == h->note && a->held[i].track == h->track)
            return 1;
    return 0;
}

/* the tracks the arrows and the track pads switch between, and a pad past them: the parts and lanes layout has 4 (jank_lpapp.h), else the unit's */
static unsigned track_limit(const struct jlapp *a) { return a->lanes ? JLAPP_NOTE_TRACKS : JLN_TRACKS_OF(&a->n); }
static int no_track(const struct jlapp *a, uint8_t t) { return JLN_NO_TRACK_OF(&a->n, t) || (unsigned)t >= track_limit(a); }

void jlapp_set_lane_layout(struct jlapp *a, int on) { a->lanes = on != 0; }

/* the rows the track pads take from the bottom of the layout */
static uint8_t note_shift(const struct jlapp *a) { return a->track_pads ? (uint8_t)JLAPP_TRACK_ROWS : 0u; }

static size_t pad_event(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max)
{
    uint32_t i = ev->row * 8u + ev->col;
    struct jlapp_held *h = &a->held[i];
    if (ev->value) {
        struct jln_pad p;
        if (h->note >= 0 || max < 1 || ev->row < note_shift(a))
            return 0;
        jln_pad(&a->n, a->scale, ev->col, (uint8_t)(ev->row - note_shift(a)), &p);
        if (p.note < 0)
            return 0;
        if (!a->can_play) {
            jlapp_say_why_not(a);
            return 0;
        }
        h->note = p.note;
        h->track = a->n.track;
        jlapp_act(out, JLAPP_ACT_NOTE_ON, h->track, (uint8_t)p.note);
        out->vel = ev->value;
        return 1;
    }
    if (h->note < 0)
        return 0;
    {
        struct jlapp_held was = *h;
        h->note = -1;
        if (held_elsewhere(a, i, &was) || max < 1)
            return 0;
        return jlapp_act(out, JLAPP_ACT_NOTE_OFF, was.track, (uint8_t)was.note);
    }
}

/* The track a pad of the bottom rows stands for, laid out as the Digitone's trig keys are: tracks 1..8 in the upper of the two rows (pad row 1), 9..16 in the
 * lower one (pad row 0) (owner 2026-11-24); a unit with 8 tracks or fewer has one row. A pad past the unit's last track: JLN_NO_TRACK, dark, does nothing */
static uint8_t track_of_pad(uint8_t row, uint8_t col) { return (uint8_t)((JLAPP_TRACK_ROWS - 1u - row) * 8u + col); }

/* a track pad triggers its track (TRIGGER, and SPLIT's upper row: tracks 1-8), else it selects (SELECT, SPLIT's bottom row) or, with the pads off, only shows */
static int pad_triggers(const struct jlapp *a, uint8_t t)
{
    return a->track_pads == JLAPP_TRACKS_TRIGGER || (a->track_pads == JLAPP_TRACKS_SPLIT && t < JLAPP_SPLIT_TRIGGERS);
}

/* a pad of the two bottom rows while the track pads are on: it plays that track's own note */
static size_t chose_track(struct jlapp *a, uint8_t before, int announce, struct jlapp_act *out, size_t max);

static size_t track_pad_event(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max)
{
    uint8_t t = track_of_pad(ev->row, ev->col);
    uint16_t bitv = (uint16_t)(1u << t);
    if (no_track(a, t))
        return 0;
    if (!pad_triggers(a, t) && ev->value) {   /* SELECT (or SPLIT's bottom row): the pad's track becomes the current one, nothing sounds */
        uint8_t before = a->n.track;
        a->note_used = 1;
        a->n.track = t;
        return chose_track(a, before, 1, out, max);
    }
    if (ev->value) {
        if ((a->track_held & bitv) || max < 1)
            return 0;
        if (!a->can_play) {
            jlapp_say_why_not(a);
            return 0;
        }
        a->track_held |= bitv;
        return jlapp_act(out, JLAPP_ACT_TRACK_ON, t, 0);
    }
    if (!(a->track_held & bitv))
        return 0;
    a->track_held &= (uint16_t)~bitv;
    return max < 1 ? 0 : jlapp_act(out, JLAPP_ACT_TRACK_OFF, t, 0);
}

/* The parts and lanes layout's Note mode (the User, 2026-11-29: "just show the drum mode notes in the note mode in the lower left quadrant, same position as in step seq"): on the drum track (a lane
 * counts as it) the lower-left 4x4 is the drum step mode's quadrant, the 10 lanes (yellow). Then ONLY those pads are lit (the User, 2026-11-29: "only display the yellow pads, all the rest should be
 * dark"): the keyboard, the track pads and the select overlay are dark and do nothing; the arrows choose the part. */
static int note_lanes_quadrant(const struct jlapp *a) { return a->lanes && a->mode == JLAPP_MODE_NOTE && !a->page && a->n.track >= JLN_DRUM_TRACK; }
static uint8_t note_quadrant_track(const struct jlx_ev *ev) { return jlst_lanes_track(ev->col, ev->row); }

/* a press: a lane pad plays the lane (TRACK_ON; with Record lit the unit records the hit), a spare pad nothing. The pads of Note mode under and around it are dark and do nothing */
static size_t note_quadrant_press(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max)
{
    uint8_t t = note_quadrant_track(ev);
    uint16_t bitv;
    a->note_used = 1;
    if (t == JLST_PAD_NONE)
        return 0;
    bitv = (uint16_t)(1u << t);
    if ((a->track_held & bitv) || max < 1)
        return 0;
    if (!a->can_play) {
        jlapp_say_why_not(a);
        return 0;
    }
    a->track_held |= bitv;
    return jlapp_act(out, JLAPP_ACT_TRACK_ON, t, 0);
}

/* the end of a lane pad's sound, whatever mode it is released in */
static size_t note_quadrant_release(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max)
{
    uint8_t t = note_quadrant_track(ev);
    uint16_t bitv;
    if (t == JLST_PAD_NONE || t < JLN_LANE0)
        return 0;
    bitv = (uint16_t)(1u << t);
    if (!(a->track_held & bitv) || max < 1)
        return 0;
    a->track_held &= (uint16_t)~bitv;
    return jlapp_act(out, JLAPP_ACT_TRACK_OFF, t, 0);
}

/* ---- the scale page (jank_lpapp.h): rows are counted from the top, as Launchpad 95 does, row 0 being the top one (pad row 7) ---- */
static const uint8_t WHITE_KEY[7] = {0, 2, 4, 5, 7, 9, 11};      /* C D E F G A B */
#define FROM_TOP(y) (7u - (y))
#define SCALE_PAGE_ROW 3u              /* the row above the scales: the page pads (owner 2026-11-24; the octave row that was here is gone) */
#if JLAPP_UNIT_RT
#define SCALE_PAGES(a) ((SCALES_COUNT(a) + JLAPP_SCALES_PER_PAGE - 1u) / JLAPP_SCALES_PER_PAGE)
#else
#define SCALE_PAGES(a) ((JLS_COUNT + JLAPP_SCALES_PER_PAGE - 1u) / JLAPP_SCALES_PER_PAGE)
#endif   /* ... one pad a page: the Digitone's 36 scales three, the FM-1's 16 one */
#define FIRST_SCALE_ROW 4u             /* the unit's scales in banks of 2 rows of 8 (JLAPP_SCALES_PER_PAGE) */
#define FIRST_TRACK_ROW (8u - JLAPP_TRACK_ROWS)   /* the bottom rows: the tracks, a press selects (owner 2026-11-24) */
#define FIFTH_UP 7u                   /* the circle of fifths: a fifth up is 7 semitones, a fifth down 5 */
#define FIFTH_DOWN 5u
#define MINOR_THIRD_UP 3u
#define MAJOR_SIXTH_UP 9u              /* the relative major of a minor key is a minor third up, its relative minor a minor third down (9 up) */

static uint8_t track_colour(const struct jlapp *a, uint8_t t, int trig);

static int is_black_key_pad(uint8_t x) { return x == 0 || x == 1 || x == 3 || x == 4 || x == 5; }

static void say_key(struct jlapp *a) { jlapp_say(a, "KEY %s", NOTE_NAME[a->n.key % 12u]); }

static void set_scale(struct jlapp *a, unsigned idx)
{
    const struct jln_scale *s = SCALE_GET(a, idx);
    if (s) {
        a->scale = s;
        a->scale_page = (uint8_t)(idx / JLAPP_SCALES_PER_PAGE);   /* the page of the scale in use is the one shown */
        jlapp_say(a, "SCALE %s", s->name);
    }
}

/* the scale page opens on the page that holds the scale in use */
static void show_scale_page_of_scale(struct jlapp *a)
{
    int idx = SCALE_INDEX_OF(a, a->scale);
    if (idx >= 0)
        a->scale_page = (uint8_t)((unsigned)idx / JLAPP_SCALES_PER_PAGE);
}

/* major <-> the minor last used, minor pentatonic <-> major pentatonic; another scale has no relative one */
static void relative_scale(struct jlapp *a)
{
    int idx = SCALE_INDEX_OF(a, a->scale);
    unsigned to = SCALE_AT(a, major), up = MINOR_THIRD_UP;
    struct jln *n = &a->n;
    if (idx == (int)SCALE_AT(a, major)) {
        to = a->minor_idx;
        up = MAJOR_SIXTH_UP;
    } else if (idx == (int)SCALE_AT(a, minor) || idx == (int)SCALE_AT(a, harmonic_minor) || idx == (int)SCALE_AT(a, melodic_minor)) {
        a->minor_idx = (uint8_t)idx;
    } else if (idx == (int)SCALE_AT(a, minor_pentatonic)) {
        to = SCALE_AT(a, major_pentatonic);
    } else if (idx == (int)SCALE_AT(a, major_pentatonic)) {
        to = SCALE_AT(a, minor_pentatonic);
        up = MAJOR_SIXTH_UP;
    } else {
        jlapp_say(a, "NO RELATIVE SCALE");
        return;
    }
    set_scale(a, to);
    n->key = (uint8_t)((n->key + up) % 12u);
    jlapp_say(a, "%s %s", NOTE_NAME[n->key % 12u], a->scale->name);     /* the key and the scale it is now: "A Minor" */
}

static uint8_t on_off(int on, uint8_t on_colour, uint8_t off_colour) { return on ? on_colour : off_colour; }

/* The scale page's pad (x, y): with `press`, what it does (and says); then its colour, 0 for none: Launchpad 95's (SkinMK2.py Scale.*; see jank_lpapp.h). The lights call it
 * without `press`, which writes nothing. The track rows' presses are jlapp_on_lpx_acts'. */
static uint8_t page_pad(struct jlapp *a, uint8_t x, uint8_t y, int press)
{
    static const uint8_t LAYOUT[3] = {JLN_CHORDS, JLN_DIATONIC, JLN_CHROMATIC};     /* pads 5, 6, 7 */
    static const char *const LAYOUT_NAME[3] = {"CHORDS", "DIATONIC", "CHROMATIC"};
    struct jln *n = &a->n;
    uint8_t r = (uint8_t)FROM_TOP(y);
    unsigned idx;
    if (r == 0) {
        if (x == 0) {                  /* AbsoluteRoot */
            if (press) {
                n->absolute ^= 1u;
                say_on(a, "ABSOLUTE ROOT", n->absolute);
            }
            return on_off(n->absolute, JLAPP_RED, JLAPP_RED_THIRD);
        }
        if (x == 1) {                  /* Horizontal (LP95 shows it in every layout, though only the diatonic one takes it) */
            if (press && n->layout != JLN_DIATONIC) {
                jlapp_say(a, "DIATONIC ONLY");
            } else if (press) {
                n->horizontal ^= 1u;
                say_on(a, "HORIZONTAL", n->horizontal);
            }
            return on_off(n->horizontal, JLAPP_GREEN, JLAPP_GREEN_THIRD);
        }
        if (JLAPP_FIXED_VEL && x == 2) {   /* fixed velocity (owner 2026-11-25; not Launchpad 95's): Note mode, the step modes' keyboard; the track pads always play at the track's VEL */
            if (press) {
                a->fixed_vel ^= 1u;
                say_on(a, "FIXED VELOCITY", FIXED_VEL(a));
            }
            return on_off(FIXED_VEL(a), JLAPP_COLOR_FIXED_VEL, JLAPP_COLOR_FIXED_VEL_OFF);
        }
        if (x >= 4u && x <= 6u) {      /* Mode: the layouts */
            if (press) {
                jln_set_layout(n, (enum jln_layout)LAYOUT[x - 4u]);
                jlapp_say(a, "LAYOUT %s", LAYOUT_NAME[x - 4u]);
            }
            return on_off(n->layout == LAYOUT[x - 4u], JLAPP_RED, JLAPP_RED_THIRD);
        }
        if (x == 7) {                  /* the track pads (not Launchpad 95's: its drum rack pad is here): OFF -> TRIGGER -> SELECT (owner 2026-11-25) -> SPLIT (the User 2026-12-23) */
            static const char *const NAME[JLAPP_TRACKS_MODES] = {"OFF", "TRIGGER", "SELECT", "SPLIT"};
            static const uint8_t COLOUR[JLAPP_TRACKS_MODES] = {JLAPP_COLOR_MODE, JLAPP_COLOR_TRIG_IDLE, JLAPP_COLOR_TRACK_IDLE, JLAPP_COLOR_TRACKS_SPLIT};   /* off: Note mode's light blue, then the mode's own colour */
            if (press) {
                a->track_pads = (uint8_t)((a->track_pads + 1u) % JLAPP_TRACKS_MODES);
                if (a->lanes && a->track_pads == JLAPP_TRACKS_SPLIT)   /* the parts and lanes layout: its 4 tracks are one row, SPLIT would be TRIGGER */
                    a->track_pads = JLAPP_TRACKS_OFF;
                jlapp_say(a, "TRACK PADS %s", NAME[a->track_pads]);
            }
            return COLOUR[a->track_pads];
        }
        return 0;
    }
    if (r <= 2u) {                     /* Key: row 1 the black keys, row 2 the white ones; RelativeScale (row 1 pad 3) and CircleOfFifths (row 1 pad 7 back, row 2 pad 8 on) BLUE */
        int key = r == 2u ? (x < 7u ? WHITE_KEY[x] : -1) : is_black_key_pad(x) ? WHITE_KEY[x] + 1 : -1;
        if (key >= 0) {
            if (press) {
                n->key = (uint8_t)key;
                say_key(a);
            }
            return on_off(n->key == key, JLAPP_GREEN, JLAPP_GREEN_THIRD);
        }
        if (r == 1u && x != 2u && x != 6u)
            return 0;
        if (press && r == 1u && x == 2u) {
            relative_scale(a);
        } else if (press) {
            n->key = (uint8_t)((n->key + (r == 1u ? FIFTH_DOWN : FIFTH_UP)) % 12u);
            say_key(a);
        }
        return JLAPP_BLUE;
    }
    if (r >= FIRST_TRACK_ROW)          /* the tracks: WHITE, the selected one AMBER (a track that sounds RED) */
        return track_colour(a, track_of_pad(y, x), 0);
    if (r == SCALE_PAGE_ROW) {         /* the scales' page pads, AMBER, not the scales' blue: only browsing, the scale in use is not changed */
        if (x >= SCALE_PAGES(a))
            return 0;
        if (press) {
            unsigned first = x * JLAPP_SCALES_PER_PAGE, last = first + JLAPP_SCALES_PER_PAGE;
            a->scale_page = x;
            jlapp_say(a, "SCALES %u-%u", first + 1u, last < SCALES_COUNT(a) ? last : SCALES_COUNT(a));
        }
        return on_off(x == a->scale_page, JLAPP_AMBER, JLAPP_AMBER_THIRD);
    }
    idx = a->scale_page * JLAPP_SCALES_PER_PAGE + (unsigned)(r - FIRST_SCALE_ROW) * 8u + x;   /* Modus: the two rows of the page shown */
    if (idx >= SCALES_COUNT(a))
        return 0;
    if (press)
        set_scale(a, idx);
    return on_off((int)idx == SCALE_INDEX_OF(a, a->scale), JLAPP_BLUE, JLAPP_BLUE_THIRD);
}

/* ---- buttons ---- */

static void show_track(struct jlapp *a)
{
    a->select_on = 1;
    a->select_ms = a->now_ms;
}

/* a track the Launchpad chose: shown, said, and the Digitone's active track too (not trusted back from it for a moment: jlapp_on_active_track) */
static size_t chose_track(struct jlapp *a, uint8_t before, int announce, struct jlapp_act *out, size_t max)
{
    show_track(a);
    a->hold_on = 1;
    a->hold_ms = a->now_ms;
    if (announce)
        jlapp_say(a, "TRACK %u", (unsigned)a->n.track + 1u);
    if (a->n.track == before || max < 1)
        return 0;
    return jlapp_act(out, JLAPP_ACT_SELECT, a->n.track, 0);
}

/* both left and right: FOLLOW on / off (the first press already stepped the track: put it back) */
static size_t follow_pair(struct jlapp *a, uint8_t other_idx, struct jlapp_act *out, size_t max)
{
    uint8_t stepped_to = a->n.track;
    a->n.track = a->before[other_idx];
    if (!a->follow && !(a->live_state == JDL_LIVE && a->read_ok)) {   /* it cannot run: say why, leave it off */
        if (a->live_state == JDL_LIVE)
            jlapp_say(a, "DN2 CANNOT FOLLOW");
        else
            jlapp_say(a, "DN2 NOT READY");
    } else {
        a->follow ^= 1u;
        say_on(a, "FOLLOW", a->follow);
    }
    return chose_track(a, stepped_to, 0, out, max);
}

/* left / right: the previous / next track; both together make no step but switch FOLLOW */
static size_t track_button(struct jlapp *a, unsigned idx, int dir, int pressed, struct jlapp_act *out, size_t max)
{
    uint8_t bit = (uint8_t)(1u << idx), other = (uint8_t)(1u << (1u - idx)), before = a->n.track;
    if (!pressed) {
        a->buttons &= (uint8_t)~bit;
        return 0;
    }
    a->before[idx] = before;
    if (a->lanes && a->n.track >= JLAPP_NOTE_TRACKS)   /* a lane is the drum track here: the arrows step from it */
        a->n.track = JLN_DRUM_TRACK;
    jln_track_step(&a->n, dir);
    if (a->n.track >= track_limit(a))                  /* (no step past the last of the 4) */
        a->n.track = (uint8_t)(track_limit(a) - 1u);
    if (a->buttons & other) {
        a->buttons |= bit;
        a->n.track = before;           /* this press makes no step either: the first one's step is put back by follow_pair */
        return follow_pair(a, 1u - idx, out, max);
    }
    a->buttons |= bit;
    return chose_track(a, before, 1, out, max);
}

/* ---- the modes ---- */

static struct jlst_ctx step_ctx(const struct jlapp *a, struct jln *n)
{
    struct jlst_ctx c;
    c.n = n;
    c.scale = a->scale;
    c.can_play = a->can_play;
    c.transport_playing = a->transport;
    c.now_ms = a->now_ms;
    c.recent = a->recent;
    c.recent_n = JLAPP_RECENT;
    c.deleting = a->erase_on;
#if JLAPP_UNIT_RT
    c.chord_max = a->unit->chord_max;
#endif
    c.mute_held = JLAPP_MUTE && a->mute_on;
    c.cue_held = a->cue_on;
    c.cue = a->mix.cue;
    c.cue_shown = a->mix.cue_unit;
    c.mute = a->mix.masks ? a->mix.m.mute : 0u;
    c.lanes = a->lanes;
    c.recording = a->record_on;
    c.loop_ok = a->loop_ok;
    c.chord_add = a->chord_add;
    c.step_mute = a->step_mute_ok;
    c.loop_per_track = a->loop_per_track;
    c.loop_whole = a->loop_whole;
    c.loop_extend = a->loop_extend;
    c.loop_max = a->loop_max;
    return c;
}

static int step_holds(const struct jlapp *a)
{
    if (a->step.track_held)
        return 1;
    for (unsigned i = 0; i < JLST_KEYS; i++)
        if (a->step.key_note[i] >= 0)
            return 1;
    return 0;
}

/* the step mode in force: with the parts and lanes layout (the FM-1) it follows the current track (the User 2026-11-29: "we autoswitch the stepseq based on the current track"): the drum
 * track and its lanes DRUM, a part MELODIC. jlst derives it the same way from the track at every pad and frame (jank_lpstep.c kind_of), so no frame shows the old layout */
static uint8_t lapp_step_kind_now(const struct jlapp *a)
{
    return a->lanes ? (a->n.track >= JLN_DRUM_TRACK ? JLST_DRUM : JLST_MELODIC) : a->step_kind;
}

static void lapp_sync_step_kind(struct jlapp *a)
{
    if (a->lanes)
        a->step_kind = a->step.kind = lapp_step_kind_now(a);
}

/* Custom: from Note mode into the step mode last used (melodic at first), in a step mode to the other one. With the lanes layout it only enters the step mode: the mode is the track's, nothing is said */
static void custom_button(struct jlapp *a)
{
    if (a->lanes) {
        a->mode = JLAPP_MODE_STEP;
        lapp_sync_step_kind(a);
        return;
    }
    if (a->mode == JLAPP_MODE_STEP)
        a->step_kind = a->step_kind == JLST_MELODIC ? JLST_DRUM : JLST_MELODIC;
    a->mode = JLAPP_MODE_STEP;
    a->step.kind = a->step_kind;
    jlapp_say(a, a->step_kind == JLST_MELODIC ? "MELODIC STEP" : "DRUM STEP");
}

/* the Note button: held, the scale page; a tap (short, nothing pressed on the page) from a step mode is Note mode */
static void note_button(struct jlapp *a, int down)
{
    if (down) {
        a->page = 1;
        show_scale_page_of_scale(a);
        a->note_used = 0;
        a->note_down_ms = a->now_ms;
        return;
    }
    a->page = 0;
    if (a->mode != JLAPP_MODE_NOTE && !a->note_used && (uint32_t)(a->now_ms - a->note_down_ms) < JLAPP_TAP_MS) {
        a->mode = JLAPP_MODE_NOTE;
        if (a->lanes && a->n.track >= JLAPP_NOTE_TRACKS)   /* Note mode has the 4 tracks: a lane is the drum track there */
            a->n.track = JLN_DRUM_TRACK;
        jlapp_say(a, "NOTE MODE");
    }
}

static size_t mix_act(struct jlapp_act *out, const struct jlmx_write *w);

/* ---- Mute, Solo and Grid (jank_lpapp.h, scenes 6, 7, 3) ---- */

/* a track's name in a message: LANE 3 (the parts and lanes layout), DRUM, TRACK 2; `what` the word (MUTE, SOLO), "UN" before it when `on` is 0 */
static void say_track_toggle(struct jlapp *a, const char *what, uint8_t t, int on)
{
    if (a->lanes && t >= JLN_LANE0)
        jlapp_say(a, on ? "%s LANE %u" : "UN%s LANE %u", what, (unsigned)t - JLN_LANE0 + 1u);
    else if (a->lanes && t == JLN_DRUM_TRACK)
        jlapp_say(a, on ? "%s DRUM" : "UN%s DRUM", what);
    else
        jlapp_say(a, on ? "%s TRACK %u" : "UN%s TRACK %u", what, (unsigned)t + 1u);
}

/* track t's mute (solo 0) or solo (1) toggled: the whole new mask goes out as JLAPP_ACT_MUTE (the mixer's own write, jlmx_toggle); says what it did. Without the masks the unit last said, the whole mask would
 * clobber the other tracks': nothing is written */
static size_t mask_toggle(struct jlapp *a, uint8_t t, int solo, struct jlapp_act *out, size_t max)
{
    struct jlmx_write w;
    if (max < 1)
        return 0;
    if (a->live_state != JDL_LIVE) {
        jlapp_say_why_not(a);
        return 0;
    }
    if (!a->mix_writes) {
        if (why_due(a))
            jlapp_say(a, "MIXER READ ONLY");
        return 0;
    }
    if (!jlmx_toggle(&a->mix, t, solo, a->now_ms, &w)) {
        if (!a->mix.masks && why_due(a))
            jlapp_say(a, "DN2 NOT READY");
        return 0;
    }
    say_track_toggle(a, solo ? "SOLO" : "MUTE", t, solo ? jlmx_soloed(&a->mix, t) : jlmx_muted(&a->mix, t));
    return mix_act(out, &w);
}

/* Solo (scene 7): the current track's, in Note mode too; the drum track as a whole in Note mode, the chosen lane in the drum step mode. Never on a Digitone (jlmx_set_no_solo, the User 2026-12-22) */
static size_t solo_button(struct jlapp *a, struct jlapp_act *out, size_t max) { return a->mix.no_solo ? 0u : mask_toggle(a, a->n.track, 1, out, max); }

/* The cue gesture (jank_lpapp.h): scene 7 held, on a Digitone (its cue there or not: without it a track pad says CUE NOT READY), or with a Digitone that has the track cue. A track pad pressed
 * meanwhile toggles its track's cue: the mixer's cue state (jlmx_cue_toggle), the same act */
#if JLAPP_HAS_DN2
static int cue_gesture(const struct jlapp *a) { return JLAPP_SOLO && (a->mix.cue_unit || a->mix.no_solo); }
static size_t cue_toggle(struct jlapp *a, uint8_t t, struct jlapp_act *out, size_t max)
{
    struct jlmx_write w;
    a->cue_used = 1;                   /* (also when it cannot go: the release is no solo tap) */
    if (max < 1)
        return 0;
    if (a->live_state != JDL_LIVE) {
        jlapp_say_why_not(a);
        return 0;
    }
    if (!a->mix.cue_unit) {            /* a Digitone whose cue is not there (no protocol 14 status, or its cue stream lost): nothing is sent */
        jlapp_say(a, "CUE NOT READY");
        return 0;
    }
    if (!jlmx_cue_toggle(&a->mix, t, a->now_ms, &w))
        return 0;
    say_track_toggle(a, "CUE", t, jlmx_cued(&a->mix, t));
    return mix_act(out, &w);
}
#else
#define cue_gesture(a) 0
#define cue_toggle(a, t, out, max) 0u
#endif

#if JLAPP_HAS_DN2
void jlapp_set_cue_multi(struct jlapp *a, int ok)
{
    if (!ok && !a->mix.cue_single && a->mix.cue_unit)
        jlapp_say(a, "ONE CUE AT A TIME");   /* the Digitone refused a second track (a build before its multi-track cue) */
    jlmx_set_cue_single(&a->mix, !ok);
}
#endif

static const char *const GRID_NAME[JLAPP_GRIDS] = {"1/4", "1/8", "1/16", "1/32"};

/* Grid speed (scene 3): the current track's division to the next of 1/4 1/8 1/16 1/32, round; a division that is none of them goes to 1/16 */
static size_t grid_button(struct jlapp *a, struct jlapp_act *out, size_t max)
{
    unsigned next = a->grid < JLAPP_GRIDS ? (a->grid + 1u) % JLAPP_GRIDS : (unsigned)JLAPP_GRID_16;
    if (max < 1)
        return 0;
    if (a->live_state != JDL_LIVE) {
        jlapp_say_why_not(a);
        return 0;
    }
    a->grid = (uint8_t)next;
    a->grid_track = a->n.track;
    a->grid_on = 1;
    a->grid_ms = a->now_ms;
    jlapp_say(a, a->grid_all ? "GRID %s ALL" : "GRID %s", GRID_NAME[next]);   /* ALL: one speed for the whole pattern (the Digitone's per-pattern mode) */
    return jlapp_act(out, JLAPP_ACT_GRID, a->n.track, (uint8_t)next);
}

void jlapp_set_masks(struct jlapp *a, uint32_t mute, uint32_t solo)
{
    a->masks_own = 1;
    jlmx_set_masks(&a->mix, mute, solo, a->now_ms);
}

void jlapp_set_grid(struct jlapp *a, unsigned grid) { a->grid = grid < JLAPP_GRIDS ? (uint8_t)grid : (uint8_t)JLAPP_GRID_OTHER; }

void jlapp_set_grid_ok(struct jlapp *a, int ok) { a->grid_ok = ok != 0; }

void jlapp_on_grid(struct jlapp *a, uint8_t track, uint8_t grid, uint8_t mode)
{
    if (track != a->n.track)
        return;                        /* an answer for a track the pads have left: the next read is for the current one */
    jlapp_set_grid(a, grid);
    a->grid_all = mode == 0u;
    a->grid_have = 1;
    a->grid_track = track;
    a->grid_req = track;
}

int jlapp_grid_due(struct jlapp *a, uint8_t *track)
{
    if (!JLAPP_GRID || !a->grid_ok || !a->grid_have || a->grid_all || a->live_state != JDL_LIVE || a->n.track == a->grid_track || a->n.track == a->grid_req)
        return 0;
    a->grid_req = a->n.track;          /* once for this track: an answer that never comes is not asked for again */
    *track = a->n.track;
    return 1;
}

int jlapp_masks_wanted(const struct jlapp *a)
{
    return (JLAPP_MUTE || JLAPP_SOLO) && !a->masks_own && a->live_state == JDL_LIVE && (a->mode == JLAPP_MODE_NOTE || a->mode == JLAPP_MODE_STEP);
}

/* The step modes while Mute is held: a lane / track pad of the drum quadrant toggles that track's mute (it neither selects nor plays), a key of the melodic quadrant does nothing, a step pad (below, in jlst_pad) mutes the step */
static size_t step_mute_pad(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max, int *taken)
{
    struct jlst_ctx c = step_ctx(a, &a->n);
    uint8_t t;
    *taken = 0;
    if (ev->row >= 4u) {
        if (!JLAPP_STEP_MUTE || !a->step_mute_ok) {
            *taken = 1;
            if (why_due(a))
                jlapp_say(a, "NO STEP MUTE");
        }
        return 0;
    }
    if (ev->col >= QUADRANT)
        return 0;
    *taken = 1;
    t = jlst_pad_track(&a->step, &c, ev->col, ev->row);
    return t == JLST_PAD_NONE ? 0 : mask_toggle(a, t, 0, out, max);
}

static size_t step_pad(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max)
{
    struct jlst_ctx c = step_ctx(a, &a->n);
    uint8_t before = a->n.track;
    size_t n;
    if (a->cue_on && ev->value) {      /* scene 7 held: a drum track pad cues its track (it does not select or play it); the other pads are as ever */
        uint8_t t = jlst_pad_track(&a->step, &c, ev->col, ev->row);
        if (t != JLST_PAD_NONE)
            return cue_toggle(a, t, out, max);
    }
    if (JLAPP_MUTE && a->mute_on && ev->value) {   /* Mute held: a pad mutes, it does not edit or play */
        int taken;
        n = step_mute_pad(a, ev, out, max, &taken);
        if (taken)
            return n;
        return jlst_pad(&a->step, &c, ev->col, ev->row, ev->value, out, max);   /* (a step pad, or a loop pad; a step mute says nothing: the pad colour is the feedback, the User 2026-11-29) */
    }
    n = jlst_pad(&a->step, &c, ev->col, ev->row, ev->value, out, max);
#if JLAPP_CHORD_STEP
    if (a->step.say) {                 /* a chord key the step could not take */
        jlapp_say(a, a->step.say == JLST_SAY_CHORD_FULL ? "CHORD FULL" : "NO CHORD EDIT");
        a->step.say = JLST_SAY_NONE;
    }
#endif
    if (a->n.track != before) {        /* a drum track pad chose the track */
        a->hold_on = 1;
        a->hold_ms = a->now_ms;
        if (a->lanes && a->n.track >= JLN_LANE0)
            jlapp_say(a, "LANE %u", (unsigned)a->n.track - JLN_LANE0 + 1u);
        else
            jlapp_say(a, "TRACK %u", (unsigned)a->n.track + 1u);
    } else if (ev->value && !n && !a->push && ev->row >= 4u) {   /* a step with no live control to read or write it */
        jlapp_say_why_not(a);
    }
    return n;
}

/* the palette index on a pad of the chart (y from the bottom, 0 the bottom row): reading order from the top left */
static uint8_t palette_index(const struct jlapp *a, uint8_t x, uint8_t y) { return (uint8_t)(a->palette_page * 64u + (7u - y) * 8u + x); }

/* Session (jank_lpapp.h): in the chart a press turns its page, then leaves it, as before. Elsewhere the press only starts the clock: let go within JLAPP_SESSION_HOLD_MS, it
 * is the Session page (the unit's: jank_lpapp_int.h; on it, back to where it came from); held that long, jlapp_tick opens the chart */
static void session_button(struct jlapp *a, int down)
{
    if (down) {
        if (a->mode != JLAPP_MODE_PALETTE) {
            a->sess_down = 1;
            a->sess_down_ms = a->now_ms;
        } else if (a->palette_page + 1u < JLAPP_PALETTE_PAGES) {
            a->palette_page++;
            say_chart_page(a);
        } else {
            a->mode = a->palette_prev;
            if (a->mode == JLAPP_MODE_SESSION)
                jlapp_page_open(a, 1);
            jlapp_say(a, "COLOURS OFF");
        }
        return;
    }
    if (!a->sess_down)                 /* the release of a chart press, or of the hold that opened the chart */
        return;
    a->sess_down = 0;
    if (a->mode != JLAPP_MODE_SESSION) {
        a->sess_prev = a->mode;
        a->mode = JLAPP_MODE_SESSION;
        jlapp_page_open(a, 1);         /* everything read again: patterns may have been filled or cleared since */
        jlapp_say(a, "SESSION %s", JLAPP_HALF_NAME(a, JLAPP_SESS_HALF(a)));
        return;
    }
    a->mode = a->sess_prev;
    jlapp_say(a, "SESSION OFF");
}

void jlapp_session_cancel(struct jlapp *a)
{
    a->sess_down = 0;                  /* its release: nothing */
    if (a->mode != JLAPP_MODE_PALETTE)
        return;
    a->mode = a->palette_prev;         /* the chart this hold opened goes, the mode it came from is back */
    if (a->mode == JLAPP_MODE_SESSION)
        jlapp_page_open(a, 1);
}

static size_t button_event(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max)
{
    if (ev->idx == BUTTON_NOTE) {
        note_button(a, ev->value != 0);
        return 0;
    }
    if (ev->idx == BUTTON_LEFT || ev->idx == BUTTON_RIGHT)
        return track_button(a, ev->idx - BUTTON_LEFT, ev->idx == BUTTON_LEFT ? -1 : 1, ev->value != 0, out, max);
    if (ev->idx == BUTTON_SESSION_IDX) {   /* its release counts: a short press and a hold are two things */
        session_button(a, ev->value != 0);
        return 0;
    }
    if (!ev->value)
        return 0;
    if (ev->idx == BUTTON_CUSTOM_IDX) {
        custom_button(a);
        return 0;
    }
    if (ev->idx == BUTTON_CAPTURE_IDX) {   /* the mixer, on its overview (Capture again from a sub mode comes back to it, as Launchpad 95's); a tap on Note goes back to Note mode, Custom to the step modes */
        a->mode = JLAPP_MODE_MIXER;
        jlmx_overview(&a->mix);
        jlapp_say(a, "MIXER");
        return 0;
    }
    if (ev->idx <= BUTTON_DOWN) {      /* up / down */
        int down = ev->idx == BUTTON_DOWN;
        if (a->mode == JLAPP_MODE_MIXER) {   /* the banks, as the Digitone's trig keys lie: up the upper row (1-8), down the lower (9-16) */
            if (jlmx_bank_step(&a->mix, down ? 1 : -1))
                jlapp_say(a, "TRACKS %u-%u", a->mix.bank * JLMX_COLUMNS + 1u, a->mix.bank ? JLN_TRACKS_OF(&a->n) : JLMX_COLUMNS);
        } else if (a->mode == JLAPP_MODE_SESSION) {   /* the Session page's two halves: up the first (banks A-D, slots 1-8), down the other */
            if (JLAPP_SESS_HALF(a) != down) {
                JLAPP_SESS_HALF(a) = (uint8_t)down;
                jlapp_say(a, "%s", JLAPP_HALF_NAME(a, down));
            }
        } else if (!(a->mode == JLAPP_MODE_STEP && lapp_step_kind_now(a) == JLST_DRUM)) {   /* the octave; drum step has none */
            jln_octave_step(&a->n, down ? -1 : 1);
            jlapp_say(a, "OCTAVE %u", (unsigned)a->n.octave);
        }
    }
    return 0;                          /* the rest has no job yet */
}

static const char *const VIEW_NAME[JLMX_VIEWS] = {"VOLUME", "PAN", "DELAY SEND", "REVERB SEND", "CHORUS SEND", "MUTE SOLO CUE", "MUTE SOLO CUE", "MUTE SOLO CUE"};

static size_t mix_act(struct jlapp_act *out, const struct jlmx_write *w)
{
    if (w->kind == JLMX_WRITE_VALUE) {
        jlapp_act(out, JLAPP_ACT_MIX, w->track, 0);
        out->vel = w->value;
        out->op = w->param;
    } else if (w->kind == JLMX_WRITE_CUE) {
        jlapp_act(out, JLAPP_ACT_CUE, 0, (uint8_t)(w->mask & 0xFFu));
        out->step = (uint8_t)(w->mask >> 8);
        out->vel = w->value;           /* the mode: 1 dim, 0 off */
    } else {
        jlapp_act(out, JLAPP_ACT_MUTE, 0, (uint8_t)(w->mask & 0xFFu));
        out->op = w->which;
        out->step = (uint8_t)(w->mask >> 8);
    }
    return 1;
}

/* a pad of the mixer screen: mute / solo write at the press; a fader pad is held and its release starts the slow fader (jank_lpmix.h), whose first step is written then.
 * A value row of the overview opens its sub mode (no write). Without live control it says why, and without the Digitone's mixer writes (a build without stage 6) it says
 * MIXER READ ONLY, at most every WHY_EVERY_MS */
static size_t mixer_pad(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max)
{
    struct jlmx_write w;
    if (!ev->value) {
        if (max < 1 || a->live_state != JDL_LIVE || !a->mix_writes || !jlmx_release(&a->mix, ev->col, ev->row, a->now_ms, &w))
            return 0;
        return mix_act(out, &w);
    }
    if (jlmx_open(&a->mix, ev->row)) {
        jlapp_say(a, "%s", VIEW_NAME[a->mix.view]);
        return 0;
    }
    if (jlmx_cue_press(&a->mix, ev->col, ev->row, a->now_ms, &w)) {   /* the cue pad needs no live control for its light; the host sends CUE SET only to a protocol 14 Digitone that is live */
        jlapp_say(a, "%sCUE TRACK %u", jlmx_cued(&a->mix, jlmx_pad_track(&a->mix, ev->col, ev->row)) ? "" : "UN", jlmx_pad_track(&a->mix, ev->col, ev->row) + 1u);
        return max >= 1 ? mix_act(out, &w) : 0;
    }
    if (a->live_state != JDL_LIVE) {
        jlapp_say_why_not(a);
        return 0;
    }
    if (max >= 1) {                    /* a solo pad on a Digitone: it cues while its cue is there, else does nothing; never a solo (the User 2026-12-22) */
        int sc = jlmx_solo_cue_press(&a->mix, ev->col, ev->row, a->now_ms, &w);
        if (sc == JLMX_SOLO_CUE_NOT_READY) {
            jlapp_say(a, "CUE NOT READY");
            return 0;
        }
        if (sc == JLMX_SOLO_CUE_WRITE) {
            say_track_toggle(a, "CUE", (uint8_t)jlmx_pad_track(&a->mix, ev->col, ev->row), jlmx_cued(&a->mix, jlmx_pad_track(&a->mix, ev->col, ev->row)));
            return mix_act(out, &w);
        }
    }
    if (!a->mix_writes) {
        if (why_due(a))
            jlapp_say(a, "MIXER READ ONLY");
        return 0;
    }
    if (max < 1 || !jlmx_press(&a->mix, ev->col, ev->row, a->now_ms, &w))
        return 0;
    return mix_act(out, &w);
}

#if JLAPP_RECHOLD
/* ---- Record held (jank_lpapp.h): the ring, then the clear; the timing is jlapp_pump_acts's ---- */
static size_t lapp_rec_release(struct jlapp *a, struct jlapp_act *out, size_t max)
{
    size_t n = 0;
    if (a->rh_state == JLAPP_RH_CLEARING)
        return 0;                      /* (held to the end: the clear runs on) */
    if (JLU_RECHOLD_UNIT(a) && a->rh_state == JLAPP_RH_RING && max >= 1)
        n = jlapp_act(out, JLAPP_ACT_REC_RING, a->rh_track, 0);   /* let go before the end: the ring goes, nothing is done (vel 0) */
    a->rh_state = JLAPP_RH_NONE;
    return n;
}
#if JLAPP_HAS_RH_OWN
static void lapp_rh_bar(struct jlapp *a, unsigned steps)    /* "CLEAR T3 ###....." */
{
    char bar[JLAPP_RECHOLD_BARS + 1u];
    unsigned i;
    for (i = 0; i < JLAPP_RECHOLD_BARS; i++)
        bar[i] = i < steps ? '#' : '.';
    bar[JLAPP_RECHOLD_BARS] = 0;
    a->rh_bar = (uint8_t)steps;
    jlapp_say(a, "CLEAR T%u %s", (unsigned)a->rh_track + 1u, bar);
}
static int lapp_rh_trig(const struct jlapp *a, unsigned step) { return (a->rh_trig[step >> 3] >> (step & 7u)) & 1u; }
static int lapp_rh_scanned(const struct jlapp *a) { return a->rh_pages && a->rh_seen == (uint8_t)((1u << a->rh_pages) - 1u); }
/* the clear: every step that holds a trig, a few a pass, JLAPP_RECHOLD_GAP_MS apart; waits for the pages the ring asked for */
static size_t lapp_rh_clear(struct jlapp *a, struct jlapp_act *out, size_t max)
{
    size_t n = 0;
    unsigned lim = JLST_PAGES * 16u;
    if (!lapp_rh_scanned(a) && (uint32_t)(a->now_ms - a->rh_t1) < JLAPP_RECHOLD_SCAN_MS)
        return 0;
    if ((uint32_t)(a->now_ms - a->rh_chunk_ms) < JLAPP_RECHOLD_GAP_MS)
        return 0;
    while (a->rh_cursor < lim && n < max && n < JLAPP_RECHOLD_CHUNK) {
        if (lapp_rh_trig(a, a->rh_cursor)) {
            jlapp_act(&out[n++], JLAPP_ACT_STEP, a->rh_track, 0);
            out[n - 1u].vel = 255u;
            out[n - 1u].step = a->rh_cursor;
            out[n - 1u].op = JDL_STEP_CLEAR;
            out[n - 1u].len = 255u;
        }
        a->rh_cursor++;
    }
    if (n)
        a->rh_chunk_ms = a->now_ms;
    if (a->rh_cursor >= lim && (uint32_t)(a->now_ms - a->rh_chunk_ms) >= 3u * JLAPP_RECHOLD_GAP_MS)
        a->rh_state = JLAPP_RH_DONE;   /* (the last chunk had time to be refused: a refusal rewinds, jlapp_set_step_busy) */
    return n;
}
void jlapp_set_step_busy(struct jlapp *a, uint32_t busy)
{
    uint8_t d = (uint8_t)(busy - a->rh_busy_seen);
    a->rh_busy_seen = (uint8_t)busy;
    while (d && a->rh_state == JLAPP_RH_CLEARING && a->rh_cursor) {   /* a write the Digitone refused (queue full): the last ones again */
        a->rh_cursor--;
        if (lapp_rh_trig(a, a->rh_cursor))
            d--;
    }
}
#endif
static size_t lapp_rh_pump(struct jlapp *a, struct jlapp_act *out, size_t max)
{
    uint32_t el;
    if (a->rh_state == JLAPP_RH_NONE || a->rh_state == JLAPP_RH_DONE || max < 1)
        return 0;
    if (a->live_state != JDL_LIVE) {
        a->rh_state = JLAPP_RH_NONE;
        return 0;
    }
#if JLAPP_HAS_RH_OWN
    if (!JLU_RECHOLD_UNIT(a) && a->rh_state == JLAPP_RH_CLEARING)
        return lapp_rh_clear(a, out, max);
#endif
    if (a->rh_state == JLAPP_RH_DOWN) {
        if ((uint32_t)(a->now_ms - a->rh_ms) < JLAPP_RECHOLD_ARM_MS)
            return 0;
        a->rh_state = JLAPP_RH_RING;   /* a hold: the tap's arm is undone, the ring starts */
        a->rh_t1 = a->now_ms;
        a->rh_track = a->n.track;
        a->record_on = a->rh_prev;
        a->record_hold = 1;
        a->record_ms = a->now_ms;
#if JLAPP_HAS_RH_UNIT
        if (JLU_RECHOLD_UNIT(a)) {
            jlapp_act(out, JLAPP_ACT_REC_RING, a->rh_track, 0);
            out->vel = 1u;
            return 1;
        }
#endif
#if JLAPP_HAS_RH_OWN
        memset(a->rh_trig, 0, sizeof a->rh_trig);
        a->rh_pages = a->rh_seen = 0;
        lapp_rh_bar(a, 0);
        jlapp_act(out, JLAPP_ACT_RECORD, a->rh_track, 0);
        out->vel = a->rh_prev;
        return 1;
#endif
    }
    el = a->now_ms - a->rh_t1;         /* the ring fills */
    if (a->n.track != a->rh_track) {   /* another track chosen meanwhile: the ring goes, nothing is cleared */
        a->rh_state = JLAPP_RH_DONE;
        if (JLU_RECHOLD_UNIT(a)) {
            jlapp_act(out, JLAPP_ACT_REC_RING, a->rh_track, 0);
            return 1;
        }
        return 0;
    }
    if (el >= JLAPP_RECHOLD_CLEAR_MS) {
#if JLAPP_HAS_RH_UNIT
        if (JLU_RECHOLD_UNIT(a)) {
            a->rh_state = JLAPP_RH_DONE;
            jlapp_act(out, JLAPP_ACT_REC_CLEAR, a->rh_track, 0);
            return 1;
        }
#endif
#if JLAPP_HAS_RH_OWN
        a->rh_state = JLAPP_RH_CLEARING;
        a->rh_t1 = a->now_ms;
        a->rh_cursor = 0;
        a->rh_chunk_ms = a->now_ms - JLAPP_RECHOLD_GAP_MS;
        jlapp_say(a, "T%u CLEARED", (unsigned)a->rh_track + 1u);
        return lapp_rh_clear(a, out, max);
#endif
    }
#if JLAPP_HAS_RH_OWN
    if (!JLU_RECHOLD_UNIT(a) && el * JLAPP_RECHOLD_BARS / JLAPP_RECHOLD_CLEAR_MS != a->rh_bar)
        lapp_rh_bar(a, el * JLAPP_RECHOLD_BARS / JLAPP_RECHOLD_CLEAR_MS);
#endif
    return 0;
}
#endif

size_t jlapp_pump_acts(struct jlapp *a, struct jlapp_act *out, size_t max)
{
    struct jlmx_write w[JLMX_SLIDES];
    size_t n;
#if JLAPP_RECHOLD
    if ((n = lapp_rh_pump(a, out, max)) != 0)
        return n;
#endif
    if (a->live_state != JDL_LIVE || !a->mix_writes) {
        jlmx_stop_slides(&a->mix);     /* nothing could be written: a slide does not wait to jump later */
        return 0;
    }
    n = jlmx_slides(&a->mix, a->now_ms, w, max < JLMX_SLIDES ? max : JLMX_SLIDES);
    for (size_t i = 0; i < n; i++)
        mix_act(&out[i], &w[i]);
    return n;
}

/* the scene buttons (Launchpad 95's Note mode): 5 starts / stops the transport; the others have no job yet. In the mixer they pick the view (jank_lpmix.h) */
/* Delete (scene 4), held: the Digitone erases the track's steps as its own playhead passes (LIVE ERASE); let go ends it, in any mode (it can be held into the mixer) */
static size_t delete_button(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max)
{
    if (!ev->value) {
        if (!a->erase_on || max < 1)
            return 0;
        a->erase_on = 0;
        return jlapp_act(out, JLAPP_ACT_ERASE, a->erase_track, 0);
    }
    if (a->erase_on || max < 1)
        return 0;
    if (a->live_state != JDL_LIVE) {
        jlapp_say_why_not(a);
        return 0;
    }
    a->erase_on = 1;
    a->erase_track = a->n.track;
    jlapp_say(a, "%s", JLAPP_TXT_DELETE);
    jlapp_act(out, JLAPP_ACT_ERASE, a->erase_track, 0);
    out->vel = 1;
    return 1;
}

/* Record (scene 8): arm / disarm the Digitone's own live record. The light follows at once and then the Digitone's own state (jlapp_set_record) */
static size_t record_button(struct jlapp *a, struct jlapp_act *out, size_t max)
{
    if (max < 1)
        return 0;
    if (!a->record_ok) {
        jlapp_say(a, "RECORD: DN2 TOO OLD");
        return 0;
    }
    if (a->live_state != JDL_LIVE) {
        jlapp_say_why_not(a);
        return 0;
    }
#if JLAPP_RECHOLD
    if (a->rh_state != JLAPP_RH_CLEARING) {     /* (a clear still running owns the state: this press only arms) */
        a->rh_state = JLAPP_RH_DOWN;
        a->rh_prev = a->record_on;
        a->rh_ms = a->now_ms;
    }
#endif
    a->record_on = a->record_on ? 0u : 1u;
    a->record_hold = 1;
    a->record_ms = a->now_ms;
    say_on(a, "RECORD", a->record_on);
    jlapp_act(out, JLAPP_ACT_RECORD, a->n.track, 0);
    out->vel = a->record_on;
    return 1;
}

#if JLAPP_RECORD
void jlapp_set_record(struct jlapp *a, int ok, int bits_valid, uint8_t bits, uint32_t busy_count)
{
    if (a->record_ok && !ok) {         /* a Digitone without RECORD: the button goes dark and says so on the next press */
        a->record_on = 0;
        jlapp_say(a, "RECORD: DN2 TOO OLD");
    }
    a->record_ok = ok != 0;
    if (busy_count < a->record_busy_seen)      /* the Digitone's counters restarted (live control came back) */
        a->record_busy_seen = busy_count;
    if (busy_count != a->record_busy_seen) {   /* GRID or STEP RECORDING is on: the Digitone did not arm */
        a->record_busy_seen = busy_count;
        a->record_on = 0;
        a->record_hold = 0;
        jlapp_say(a, "GRID/STEP REC IS ON");
    }
    if (bits_valid && !(a->record_hold && (uint32_t)(a->now_ms - a->record_ms) < JLAPP_RECORD_HOLD_MS))
        a->record_on = (bits & (JDL_REC_ARMED | JDL_REC_RECORDING)) != 0;
}
#endif

/* scene 5: while the Digitone leads, its TRANSPORT (PLAY / STOP: no clock, no Start byte from Jank); else Jank's session, as before (another unit: its own transport) */
static size_t start_stop(struct jlapp *a, struct jlapp_act *out, size_t max)
{
    if (max < 1)
        return 0;
#if JLAPP_HAS_DN2
    if (!JLU_CLIPS(a)) {
        uint8_t op;
        if (jltr_press(&a->tr, a->live_state == JDL_LIVE, a->now_ms, &op)) {
            jlapp_say(a, op == JDL_TR_PLAY ? "START" : "STOP");
            jlapp_act(out, JLAPP_ACT_DN2_TRANSPORT, 0, 0);
            out->vel = op;
            return 1;
        }
    }
#endif
    jlapp_say(a, a->transport ? "STOP" : "START");
    return jlapp_act(out, JLAPP_ACT_TRANSPORT, a->n.track, 0);
}

/* UNDO (scene 1) / REDO (scene 2): one act per press when the unit has a level; else EMPTY and nothing else */
static size_t lapp_undo_button(struct jlapp *a, int redo, struct jlapp_act *out, size_t max)
{
    if (!(redo ? a->can_redo : a->can_undo)) {
        jlapp_say(a, "EMPTY");
        return 0;
    }
    if (max < 1)
        return 0;
    a->undo_which = redo ? 2u : 1u;
    a->undo_ms = a->now_ms;
    if (redo)
        a->can_undo = 1;               /* (the unit says its own state at the next pass) */
    else
        a->can_redo = 1;
    jlapp_say(a, redo ? "REDO" : "UNDO");
    return jlapp_act(out, redo ? JLAPP_ACT_REDO : JLAPP_ACT_UNDO, a->n.track, 0);
}

void jlapp_set_undo(struct jlapp *a, int can_undo, int can_redo)
{
    a->can_undo = can_undo != 0;
    a->can_redo = can_redo != 0;
}

/* the scene buttons; a unit without Delete or Record (jank_lpunit.h JLAPP_ERASE, JLAPP_RECORD) has them dark, doing nothing */
static size_t side_event(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max)
{
    int own_scene = a->mode == JLAPP_MODE_MIXER || a->mode == JLAPP_MODE_SESSION;   /* the Session page has no Delete or Record (owner 2026-11-25) */
    if (JLAPP_MUTE && ev->idx == JLAPP_SIDE_MUTE && !ev->value && a->mute_on) {   /* Mute let go, in whatever mode it is by now: the mutes stay as set */
        a->mute_on = 0;
        return 0;
    }
    if (ev->idx == JLAPP_SIDE_SOLO && !ev->value && a->cue_on) {   /* scene 7 let go after the cue gesture's press: a tap (no track pad pressed) is Solo, in Note and the step modes; on a Digitone nothing */
        a->cue_on = 0;
        return !a->cue_used && !own_scene ? solo_button(a, out, max) : 0;
    }
#if JLAPP_RECHOLD && JLAPP_RECORD
    if (ev->idx == JLAPP_SIDE_RECORD && !ev->value)   /* Record let go, in whatever mode it is by now */
        return lapp_rec_release(a, out, max);
#endif
    if (JLAPP_ERASE && ev->idx == JLAPP_SIDE_DELETE && (!own_scene || (!ev->value && a->erase_on)))
        return delete_button(a, ev, out, max);
    if (a->mode == JLAPP_MODE_MIXER) {
        if (ev->value && jlmx_scene(&a->mix, ev->idx))
            jlapp_say(a, "%s", VIEW_NAME[a->mix.view]);
        return 0;
    }
    if (JLU_UNDO(a) && (ev->idx == JLAPP_SIDE_UNDO || ev->idx == JLAPP_SIDE_REDO) && a->mode != JLAPP_MODE_SESSION)
        return ev->value ? lapp_undo_button(a, ev->idx == JLAPP_SIDE_REDO, out, max) : 0;
    if (JLAPP_RECORD && ev->idx == JLAPP_SIDE_RECORD && ev->value && a->mode != JLAPP_MODE_SESSION)
        return record_button(a, out, max);
    if (JLAPP_GRID && a->grid_ok && ev->idx == JLAPP_SIDE_GRID && ev->value && a->mode != JLAPP_MODE_SESSION)
        return grid_button(a, out, max);
    if (JLAPP_MUTE && ev->idx == JLAPP_SIDE_MUTE && a->mode != JLAPP_MODE_SESSION) {
        a->mute_on = ev->value != 0;
        return 0;
    }
    if (JLAPP_SOLO && ev->idx == JLAPP_SIDE_SOLO && ev->value && a->mode != JLAPP_MODE_SESSION && cue_gesture(a)) {   /* a Digitone: held, scene 7 cues; a tap's solo (another unit's) waits for the release */
        a->cue_on = 1;
        a->cue_used = 0;
        return 0;
    }
    if (JLAPP_SOLO && ev->idx == JLAPP_SIDE_SOLO && ev->value && a->mode != JLAPP_MODE_SESSION)
        return solo_button(a, out, max);
    if (ev->idx != JLAPP_SIDE_START_STOP || !ev->value)
        return 0;
    return start_stop(a, out, max);    /* the Digitone's TRANSPORT, or Jank's session (jank_lptrans.h) */
}

static size_t lpx_acts(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max)
{
    if (ev->kind == JLX_SIDE)
        return side_event(a, ev, out, max);
    if (ev->kind == JLX_PAD && ev->row < 8u && ev->col < 8u) {
        int track_pad = a->track_pads && ev->row < JLAPP_TRACK_ROWS;
        if (a->page && ev->value) {    /* a press on the scale page edits it; a release still ends a note that was down before the page opened */
            int idx0 = SCALE_INDEX_OF(a, a->scale), idx1;
            uint8_t key0 = a->n.key, before = a->n.track;
            a->note_used = 1;
            if (ev->row < JLAPP_TRACK_ROWS) {   /* the two bottom rows of the page select a track (owner 2026-11-24) */
                if (no_track(a, track_of_pad(ev->row, ev->col)))
                    return 0;
                a->n.track = track_of_pad(ev->row, ev->col);
                return chose_track(a, before, 1, out, max);
            }
            page_pad(a, ev->col, ev->row, 1);
            idx1 = SCALE_INDEX_OF(a, a->scale);
            if (max >= 1 && idx1 >= 0 && (idx1 != idx0 || a->n.key != key0)) {   /* the scale or the key changed: the Digitone is told */
                jlapp_act(out, JLAPP_ACT_SCALE, a->n.track, (uint8_t)idx1);
                out->vel = a->n.key;
                return 1;
            }
            return 0;
        }
        if (a->lanes && !ev->value && ev->row < QUADRANT && ev->col < QUADRANT) {   /* a lane pad of Note mode's drum quadrant ends where it began */
            size_t n = note_quadrant_release(a, ev, out, max);
            if (n)
                return n;
        }
        if (a->cue_on && ev->value && a->mode == JLAPP_MODE_NOTE && !a->page && !note_lanes_quadrant(a) && ev->row < JLAPP_TRACK_ROWS) {   /* scene 7 held, Note mode: a track pad (the bottom rows) cues */
            uint8_t t = track_of_pad(ev->row, ev->col);
            return no_track(a, t) ? 0 : cue_toggle(a, t, out, max);
        }
        if (JLAPP_MUTE && ev->value && a->mute_on && a->mode == JLAPP_MODE_NOTE && !a->page) {   /* Mute held, Note mode: a lane pad (the drum track) or a track pad (the bottom rows) mutes */
            int quad = note_lanes_quadrant(a);
            uint8_t t = JLST_PAD_NONE;
            if (quad && ev->row < QUADRANT && ev->col < QUADRANT)
                t = note_quadrant_track(ev);
            else if (!quad && ev->row < JLAPP_TRACK_ROWS && !no_track(a, track_of_pad(ev->row, ev->col)))
                t = track_of_pad(ev->row, ev->col);
            if (t != JLST_PAD_NONE)
                return mask_toggle(a, t, 0, out, max);
            if (quad || ev->row < JLAPP_TRACK_ROWS)
                return 0;              /* (a dark pad: nothing) */
        }
        if (ev->value && note_lanes_quadrant(a)) {   /* the drum track's Note mode: a lane pad plays, every other pad is dark and does nothing */
            if (ev->row < QUADRANT && ev->col < QUADRANT && a->held[ev->row * 8u + ev->col].note < 0)
                return note_quadrant_press(a, ev, out, max);
            return 0;
        }
        if (a->mode == JLAPP_MODE_PALETTE && ev->value) {   /* the colour chart: a pad says its palette index */
            jlapp_say(a, "COLOUR %u", (unsigned)palette_index(a, ev->col, ev->row));
            return 0;
        }
        if (a->mode == JLAPP_MODE_SESSION) {   /* the Session page: a press, the release of its held pad (another release still ends a note that was down when it opened, below) */
            size_t n = jlapp_session_pad(a, ev, out, max);
            if (n || ev->value)
                return n;
        }
        if (a->mode == JLAPP_MODE_MIXER && !(!ev->value && step_holds(a) && ev->row < QUADRANT && ev->col < QUADRANT))   /* (a note held when the mode changed still ends below) */
            return mixer_pad(a, ev, out, max);
        if (a->mode == JLAPP_MODE_STEP || (!ev->value && step_holds(a) && ev->row < QUADRANT && ev->col < QUADRANT))   /* a release also ends a step mode pad's note after a mode change */
            return step_pad(a, ev, out, max);
        if (track_pad && (ev->value || (a->track_held & (1u << track_of_pad(ev->row, ev->col)))))
            return track_pad_event(a, ev, out, max);
        return pad_event(a, ev, out, max);
    }
    if (ev->kind == JLX_TOP)
        return button_event(a, ev, out, max);
    return 0;
}

size_t jlapp_on_lpx_acts(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max)
{
    size_t n;
    lapp_sync_step_kind(a);                 /* (a track that changed some other way: the mode is already the track's) */
    n = lpx_acts(a, ev, out, max);
    lapp_sync_step_kind(a);
    if (FIXED_VEL(a))                  /* fixed velocity: every note the pads start plays at the track's own VEL (PLAY's velocity 0, docs/live-control.md 53) */
        for (size_t i = 0; i < n; ++i)
            if (out[i].kind == JLAPP_ACT_NOTE_ON)
                out[i].vel = 0;
    return n;
}

/* ---- from the Digitone ---- */

void jlapp_on_dn2_scale(struct jlapp *a, unsigned idx, int has_root, unsigned root)
{
    int first = !a->dn2_seen;
    if (idx >= SCALES_COUNT(a))
        return;
    if (first || idx != a->dn2_idx) {  /* the Digitone's scale is new to us: take it (no message: the Digitone's own screen says it) */
        a->scale = SCALE_GET(a, idx);
        a->scale_page = (uint8_t)(idx / JLAPP_SCALES_PER_PAGE);
    }
    if (has_root && root < 12u && (first || !a->dn2_has_root || root != a->dn2_root))
        a->n.key = (uint8_t)root;
    a->dn2_seen = 1;
    a->dn2_idx = (uint8_t)idx;
    a->dn2_has_root = has_root != 0 && root < 12u;
    a->dn2_root = (uint8_t)(a->dn2_has_root ? root : 0u);
}

int jlapp_following(const struct jlapp *a) { return a->follow && a->live_state == JDL_LIVE && a->read_ok; }

void jlapp_on_active_track(struct jlapp *a, unsigned track)
{
    if (!a->follow || track >= JLN_TRACKS_OF(&a->n) || track == a->n.track)
        return;
    if (a->lanes && track == JLN_DRUM_TRACK && a->n.track > JLN_DRUM_TRACK)
        return;                        /* (a lane is the drum track the unit reports) */
    if (a->hold_on && (uint32_t)(a->now_ms - a->hold_ms) < JLAPP_FOLLOW_HOLD_MS)
        return;
    a->n.track = (uint8_t)track;
    lapp_sync_step_kind(a);
    show_track(a);
}

void jlapp_on_push(struct jlapp *a, const struct jdl_note *notes, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        struct jlapp_recent *r = &a->recent[a->recent_head];
        if (notes[i].track >= JLN_TRACKS_OF(&a->n) || notes[i].note > 127u)
            continue;
        r->at_ms = a->now_ms;
        r->track = notes[i].track;
        r->note = notes[i].note;
        r->used = 1;
        a->recent_head = (uint8_t)((a->recent_head + 1u) % JLAPP_RECENT);
        if (notes[i].track == a->n.track)      /* the step that played, for the step modes' playhead */
            jlst_on_push(&a->step, notes[i].track, notes[i].step, a->now_ms);
    }
}

uint32_t jlapp_next_light_ms(const struct jlapp *a, uint32_t now_ms)
{
    uint32_t left = a->push ? jlapp_next_fade_ms(a->recent, JLAPP_RECENT, now_ms) : 0u;
#if JLAPP_HAS_DN2
    if (!JLU_CLIPS(a) && a->step.head_on && (uint32_t)(now_ms - a->step.head_ms) < JLST_HEAD_MS) {   /* the step modes' playhead: lit as long as a pushed note */
        uint32_t h = JLST_HEAD_MS - (uint32_t)(now_ms - a->step.head_ms);
        if (!left || h < left)
            left = h;
    }
#endif
    return left;
}

static void refresh_clock(struct jlapp *a) { jlst_set_clock(&a->step, a->transport && a->beat_ok, a->tick16); }

void jlapp_set_transport(struct jlapp *a, int playing)
{
    a->transport = playing != 0;
#if JLAPP_HAS_DN2
    jltr_set_jank(&a->tr, playing, a->now_ms);   /* (a change Jank made: the Digitone following it is not sent back) */
#endif
    refresh_clock(a);
}

#if JLAPP_HAS_DN2
void jlapp_on_dn2_rt(struct jlapp *a, uint8_t byte) { jlst_on_rt(&a->step, byte, a->now_ms); }
#endif

void jlapp_set_beat(struct jlapp *a, int known, uint32_t tick16)
{
    a->beat_ok = known != 0;
    a->tick16 = tick16;
    refresh_clock(a);
}

size_t jlapp_step_wanted(const struct jlapp *a, uint8_t pages[JLST_WANT_MAX])
{
#if JLAPP_HAS_RH_OWN
    if (!JLU_RECHOLD_UNIT(a) && (a->rh_state == JLAPP_RH_RING || a->rh_state == JLAPP_RH_CLEARING) && a->live_state == JDL_LIVE && !lapp_rh_scanned(a)) {
        size_t n = 0;                  /* a Record hold's clear needs every page of its track (which steps hold a trig) */
        for (unsigned p = 0; p < (a->rh_pages ? a->rh_pages : 1u) && n < JLST_WANT_MAX; p++)
            if (!((a->rh_seen >> p) & 1u))
                pages[n++] = (uint8_t)p;
        return n;
    }
#endif
    if (a->mode != JLAPP_MODE_STEP || a->live_state != JDL_LIVE)
        return 0;
    return jlst_wanted(&a->step, pages);
}

void jlapp_on_page(struct jlapp *a, const struct jdl_page *pg)
{
#if JLAPP_HAS_RH_OWN
    if (!JLU_RECHOLD_UNIT(a) && (a->rh_state == JLAPP_RH_RING || a->rh_state == JLAPP_RH_CLEARING) && pg->track == a->rh_track && pg->pages && pg->pages <= JLST_PAGES && pg->page < pg->pages) {
        uint8_t *t = &a->rh_trig[pg->page * 2u];
        t[0] = t[1] = 0;
        for (unsigned i = 0; i < JDL_PAGE_STEPS; i++)
            t[i >> 3] |= (uint8_t)((pg->step[i].trig != 0) << (i & 7u));
        a->rh_pages = pg->pages;
        a->rh_seen |= (uint8_t)(1u << pg->page);
    }
#endif
    jlst_on_page(&a->step, a->n.track, pg, a->now_ms);
}

void jlapp_set_loop_unit(struct jlapp *a, int loop_ok, int per_track, unsigned max_len, int extend)
{
    a->loop_ok = loop_ok != 0;
    a->step.paged = !a->loop_ok;       /* page pads until the unit can loop */
    a->loop_per_track = per_track != 0;
    a->loop_extend = extend != 0;
    a->loop_max = (uint8_t)(max_len > 128u ? 128u : max_len);
}

void jlapp_set_chord_add(struct jlapp *a, int ok) { a->chord_add = ok != 0; }

void jlapp_set_step_notes(struct jlapp *a, int ok) { a->step_notes = ok != 0; }

void jlapp_set_step_mute(struct jlapp *a, int ok) { a->step_mute_ok = ok != 0; }

int jlapp_step_notes_due(struct jlapp *a, uint8_t *track, uint8_t *step)
{
    int due = a->mode == JLAPP_MODE_STEP && jlst_take_notes_due(&a->step, a->now_ms, step);
    *track = a->n.track;
    return due && a->live_state == JDL_LIVE && a->chord_add && a->step_notes;
}

void jlapp_on_step_notes(struct jlapp *a, const struct jdl_step_notes *sn) { jlst_on_step_notes(&a->step, a->n.track, sn); }

void jlapp_set_chord_refused(struct jlapp *a, uint32_t count)
{
    if (count < a->chord_full_seen)    /* the counters restarted (jdl_init) */
        a->chord_full_seen = count;
    if (count != a->chord_full_seen) {
        a->chord_full_seen = count;
        jlapp_say(a, "CHORD FULL");
    }
}

void jlapp_set_loop_whole(struct jlapp *a, int whole) { a->loop_whole = whole != 0; }

void jlapp_on_loop(struct jlapp *a, uint8_t start, uint8_t len) { jlst_set_loop(&a->step, start, len, a->now_ms); }

int jlapp_step_stale(struct jlapp *a) { return a->mode == JLAPP_MODE_STEP && jlst_take_stale(&a->step); }

int jlapp_step_urgent(const struct jlapp *a) { return a->mode == JLAPP_MODE_STEP && a->live_state == JDL_LIVE && jlst_urgent(&a->step, a->n.track); }

size_t jlapp_release_acts(struct jlapp *a, struct jlapp_act *out, size_t max)
{
    size_t n = 0;
    for (uint32_t i = 0; i < JLAPP_PADS && n < max; i++) {
        struct jlapp_held was = a->held[i];
        if (was.note < 0)
            continue;
        for (uint32_t j = i; j < JLAPP_PADS; j++)          /* one end for a note that several pads hold */
            if (a->held[j].note == was.note && a->held[j].track == was.track)
                a->held[j].note = -1;
        n += jlapp_act(&out[n], JLAPP_ACT_NOTE_OFF, was.track, (uint8_t)was.note);
    }
    n += jlapp_tracks_off(&a->track_held, out + n, max - n);
    a->mute_on = 0;
    a->cue_on = 0;
#if JLAPP_RECHOLD
    if (JLU_RECHOLD_UNIT(a) && a->rh_state == JLAPP_RH_RING && n < max)   /* the Launchpad went away with the ring filling: it is cancelled */
        n += jlapp_act(&out[n], JLAPP_ACT_REC_RING, a->rh_track, 0);
    a->rh_state = JLAPP_RH_NONE;
#endif
    if (JLAPP_ERASE && a->erase_on && n < max) {   /* the Delete button was held: the Digitone stops erasing */
        a->erase_on = 0;
        n += jlapp_act(&out[n], JLAPP_ACT_ERASE, a->erase_track, 0);
    }
    return n + jlst_release(&a->step, out + n, max - n);
}

/* ---- lights ---- */

/* a pushed note sounded in the last JLAPP_PUSH_LIGHT_MS on this track (and with this pitch, unless note < 0), while live control is on */
static int pushed(const struct jlapp *a, uint8_t track, int note) { return a->push && jlapp_played(a->recent, JLAPP_RECENT, a->now_ms, track, note); }

/* a track pad's colour (jank_lpapp.h): the 16 track pads' rule (jank_lpstep.h jlst_track_pad_colour, the User 2026-12-23): muted > cued > selected > plain, a track that sounds (or whose
 * pad is down) full; `trig`: the track pads in TRIGGER (or SPLIT's upper row), plain YELLOW, else WHITE. The parts and lanes layout (the FM-1's 4 pads) keeps its own colours */
static uint8_t track_colour(const struct jlapp *a, uint8_t t, int trig)
{
    int muted, played;
    if (no_track(a, t))
        return 0;
    muted = JLAPP_MUTE && jlmx_muted(&a->mix, t);
    played = ((a->track_held >> t) & 1u) || pushed(a, t, -1);
    if (a->lanes) {                    /* the parts and lanes layout: the parts LIGHT_BLUE, the drum track YELLOW (a lane being the current track is the drum track), the one chosen bright, the others a third */
        int cur = t == a->n.track || (t == JLN_DRUM_TRACK && a->n.track > JLN_DRUM_TRACK);
        if (muted)                     /* a muted track: RED_THIRD, the current one RED_HALF (it does not sound: the red is for a track that does) */
            return t == a->n.track ? JLAPP_COLOR_MUTED_CURRENT : JLAPP_COLOR_MUTED_PAD;
        if (played)
            return JLST_COLOR_TRACK_PLAYING;
        if (t < JLN_PARTS)
            return cur ? JLST_COLOR_PART : JLST_COLOR_PART_DIM;
        return cur ? JLST_COLOR_TRACK_IDLE : JLST_COLOR_DRUM_DIM;
    }
    return jlst_track_pad_colour(muted, a->mix.cue_unit && jlmx_cued(&a->mix, t), t == a->n.track, played, trig ? JLAPP_COLOR_TRIG_IDLE : JLAPP_COLOR_TRACK_IDLE);
}

void jlapp_set_dn2(struct jlapp *a, int present) { a->dn2_present = present != 0; }

/* an arrow: green, dim at the end of what it does (Launchpad 95's Note.Octave); left and right amber while FOLLOW is on */
static uint8_t arrow(int can, int follow) { return follow ? on_off(can, JLAPP_COLOR_FOLLOW_ON, JLAPP_COLOR_FOLLOW_OFF) : on_off(can, JLAPP_COLOR_ARROW_ON, JLAPP_COLOR_ARROW_OFF); }

/* Note mode's drum quadrant (jank_lpstep.h jlst_lanes_track): the lanes YELLOW, RED while down or sounding, every other pad of the quadrant dark */
static uint8_t note_quadrant_colour(const struct jlapp *a, uint8_t x, uint8_t y)
{
    uint8_t t = jlst_lanes_track(x, y);
    if (t == JLST_PAD_NONE)
        return 0;
    if (JLAPP_MUTE && jlmx_muted(&a->mix, t))   /* a muted lane: dim red (Note mode's current track is the drum track: the lane is not chosen) */
        return JLAPP_COLOR_MUTED_PAD;
    if (((a->track_held >> t) & 1u) || pushed(a, t, -1))
        return JLST_COLOR_TRACK_PLAYING;
    return JLST_COLOR_TRACK_IDLE;
}

/* the 64 pads in Note mode, on the scale page and in the colour chart (the other modes draw theirs: jlapp_frame) */
static void pads_frame(const struct jlapp *a, struct jlx_frame *f)
{
    uint8_t own[16], shift = note_shift(a);
    int quad = note_lanes_quadrant(a);
    /* the track pads, or the track just chosen. Not with the parts and lanes layout (the User, 2026-11-29: "the bottom 2 rows are strange and then fix themselves"): its 4 tracks are chosen with the
     * arrows and said in the message, so a track change does not paint the keyboard's bottom rows for a second (only the track pads, when they are switched on, take them) */
    int mute_rows = JLAPP_MUTE && a->mute_on && a->mode == JLAPP_MODE_NOTE && !a->page && !quad;   /* Mute held: the bottom rows are the track pads, to mute */
    int cue_rows = a->cue_on && a->mode == JLAPP_MODE_NOTE && !a->page && !quad;   /* scene 7 held (the cue gesture): the same, to cue (a cued track's pad is purple: track_colour) */
    int track_rows = shift || mute_rows || cue_rows || (!a->lanes && a->select_on && (uint32_t)(a->now_ms - a->select_ms) < JLAPP_SELECT_MS);
    memset(own, 0, sizeof own);
    for (uint32_t i = 0; i < JLAPP_PADS; i++) {
        const struct jlapp_held *h = &a->held[i];
        if (h->note >= 0 && h->track == a->n.track)
            own[h->note >> 3] |= (uint8_t)(1u << (h->note & 7));
    }
    for (uint8_t i = 0; i < JLAPP_PADS; i++) {
        uint8_t x = i & 7u, y = i >> 3, c;
        struct jln_pad p;
        if (a->page) {
            c = page_pad((struct jlapp *)a, x, y, 0);   /* (no press: nothing is written) */
        } else if (a->mode == JLAPP_MODE_PALETTE) {   /* the colour chart: the palette index is the colour */
            c = palette_index(a, x, y);
        } else if (quad) {             /* the drum track's Note mode (the parts and lanes layout): the lanes, and nothing else lit */
            c = x < QUADRANT && y < QUADRANT ? note_quadrant_colour(a, x, y) : 0;
        } else if (y < JLAPP_TRACK_ROWS && track_rows) {
            c = track_colour(a, track_of_pad(y, x), pad_triggers(a, track_of_pad(y, x)));   /* (SELECT, SPLIT's bottom row, or the overlay with the pads off: as the track rows) */
        } else {
            jln_pad(&a->n, a->scale, x, (uint8_t)(y - shift), &p);
            c = jln_color(&p, p.note >= 0 && (((own[p.note >> 3] >> (p.note & 7)) & 1) || pushed(a, a->n.track, p.note)));
        }
        f->led[JLX_PAD0 + i].color = c;
    }
}

void jlapp_frame(const struct jlapp *a, struct jlx_frame *f)
{
    int up = -1, down = 0, step = a->mode == JLAPP_MODE_STEP;
    memset(f, 0, sizeof *f);
    if (!a->dn2_present)
        return;                        /* no Digitone: everything dark */
    if (a->page || a->mode == JLAPP_MODE_NOTE || a->mode == JLAPP_MODE_PALETTE) {
        pads_frame(a, f);
    } else if (step) {                 /* the step modes draw all 64 pads */
        struct jln n = a->n;
        struct jlst_ctx c = step_ctx(a, &n);
        jlst_frame(&a->step, &c, f);
    } else if (a->mode == JLAPP_MODE_MIXER) {   /* so does the mixer */
        jlmx_frame(&a->mix, a->now_ms, f);
    } else {                           /* and the Session page: the patterns */
        jlapp_page_frame(a, f);
    }
    /* up / down: the mixer's banks (up goes to tracks 1-8, down to 9-16), the Session page's halves (up the first), else the octave (drum step has none); dim where there
     * is nothing further */
    if (a->mode == JLAPP_MODE_MIXER) {
        up = a->mix.bank > 0u;
        down = a->mix.bank + 1u < JLMX_BANKS;
    } else if (a->mode == JLAPP_MODE_SESSION) {
        up = JLAPP_SESS_HALF(a);
        down = !JLAPP_SESS_HALF(a);
    } else if (!(step && lapp_step_kind_now(a) == JLST_DRUM)) {
        up = a->n.octave + 1u < jln_octaves(&a->n);
        down = a->n.octave > 0u;
    }
    if (up >= 0) {
        f->led[JLX_TOP0 + BUTTON_UP].color = arrow(up, 0);
        f->led[JLX_TOP0 + BUTTON_DOWN].color = arrow(down, 0);
    }
    f->led[JLX_TOP0 + BUTTON_LEFT].color = arrow(a->n.track > 0u, a->follow);
    f->led[JLX_TOP0 + BUTTON_RIGHT].color = arrow(a->n.track + 1u < track_limit(a), a->follow);
    f->led[JLX_TOP0 + BUTTON_NOTE].color = on_off(a->mode == JLAPP_MODE_NOTE, JLAPP_COLOR_MODE, JLAPP_COLOR_MODE_DIM);
    /* A button that does something is always lit: dim when its mode is not on, full when it is (owner 2026-11-24). Custom leads to the step mode last used (melodic at
     * first): deep blue for melodic, yellow for drum (owner 2026-11-25). */
    f->led[JLX_TOP0 + BUTTON_CUSTOM_IDX].color = lapp_step_kind_now(a) == JLST_MELODIC ? on_off(step, JLAPP_COLOR_CUSTOM_MELODIC, JLAPP_COLOR_CUSTOM_MELODIC_DIM)
                                                                              : on_off(step, JLAPP_COLOR_CUSTOM_DRUM, JLAPP_COLOR_CUSTOM_DRUM_DIM);
    /* the mixer's button (Launchpad 95's Mixer: MINT, dim when it is not on), always lit */
    f->led[JLX_TOP0 + BUTTON_CAPTURE_IDX].color = on_off(a->mode == JLAPP_MODE_MIXER, JLMX_COLOR_BUTTON, JLMX_COLOR_BUTTON_DIM);
    f->led[JLX_TOP0 + BUTTON_SESSION_IDX].color = on_off(a->mode == JLAPP_MODE_PALETTE || a->mode == JLAPP_MODE_SESSION, JLAPP_COLOR_PALETTE_ON, JLAPP_COLOR_PALETTE_OFF);   /* white on the page or in the chart, dim grey otherwise */
    if (a->mode == JLAPP_MODE_MIXER) {   /* the scene buttons pick the view; start / stop is the other modes' */
        for (uint8_t i = 0; i < 8u; i++)
            f->led[JLX_SIDE0 + i].color = jlmx_scene_colour(&a->mix, i);
        return;
    }
    f->led[JLX_SIDE0 + JLAPP_SIDE_START_STOP].color = on_off(TRANSPORT_LIT(a), JLAPP_GREEN, JLAPP_GREEN_THIRD);   /* start / stop (owner 2026-11-25): always green, full while playing (the Digitone's transport while it leads), third when stopped */
    if (a->mode != JLAPP_MODE_SESSION) {   /* the Session page: only start / stop (owner 2026-11-25: "rec and mute(delete/erase) should not be on session") */
        if (JLAPP_ERASE)               /* delete: bright while held */
            f->led[JLX_SIDE0 + JLAPP_SIDE_DELETE].color = on_off(a->erase_on, JLAPP_PINK, JLAPP_PINK_THIRD);
        if (JLU_UNDO(a)) {             /* undo / redo: dim, bright for a moment after a press that did something */
            int flash = a->undo_which && (uint32_t)(a->now_ms - a->undo_ms) < JLAPP_UNDO_FLASH_MS;
            f->led[JLX_SIDE0 + JLAPP_SIDE_UNDO].color = on_off(flash && a->undo_which == 1u, JLAPP_COLOR_UNDO, JLAPP_COLOR_UNDO_DIM);
            f->led[JLX_SIDE0 + JLAPP_SIDE_REDO].color = on_off(flash && a->undo_which == 2u, JLAPP_COLOR_REDO, JLAPP_COLOR_REDO_DIM);
        }
        if (JLAPP_GRID && a->grid_ok) {   /* grid speed: dim, bright for a moment after a press */
            int flash = a->grid_on && (uint32_t)(a->now_ms - a->grid_ms) < JLAPP_GRID_FLASH_MS;
            f->led[JLX_SIDE0 + JLAPP_SIDE_GRID].color = on_off(flash, JLAPP_COLOR_GRID, JLAPP_COLOR_GRID_DIM);
        }
        if (JLAPP_MUTE)                /* mute: red (the muted pads' hue, the User 2026-12-23), full while held or while a track is muted (as scene 7 is full while one is cued), else dim */
            f->led[JLX_SIDE0 + JLAPP_SIDE_MUTE].color = on_off(a->mute_on || (a->mix.masks && a->mix.m.mute != 0u), JLAPP_COLOR_MUTE, JLAPP_COLOR_MUTE_DIM);
        if (JLAPP_SOLO && cue_gesture(a))   /* cue (a Digitone): purple, bright while the Digitone reports a track cued */
            f->led[JLX_SIDE0 + JLAPP_SIDE_SOLO].color = on_off(a->mix.cue_unit && a->mix.cue != 0u, JLAPP_COLOR_CUE, JLAPP_COLOR_CUE_DIM);
        else if (JLAPP_SOLO)           /* solo: bright (the mixer's solo blue) while the current track is soloed */
            f->led[JLX_SIDE0 + JLAPP_SIDE_SOLO].color = on_off(jlmx_soloed(&a->mix, a->n.track), JLAPP_COLOR_SOLO, JLAPP_COLOR_SOLO_DIM);
        if (JLAPP_RECORD && a->record_ok)   /* record: red armed / recording, dim red off, dark when the Digitone has none */
            f->led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color = on_off(a->record_on, JLAPP_RED, JLAPP_RED_THIRD);
    }
}

int jlapp_mixer_wanted(const struct jlapp *a) { return a->mode == JLAPP_MODE_MIXER && a->live_state == JDL_LIVE; }

void jlapp_on_mixer(struct jlapp *a, const struct jdl_mixer *m)
{
    uint32_t solo;
    jlmx_on_mixer(&a->mix, m, a->now_ms);
    solo = a->mix.masks ? a->mix.m.solo : 0u;
    if (a->mix.no_solo && (solo & ~a->solo_seen) != 0u)
        jlapp_say(a, "SOLO ON THE DN2");   /* a track soloed on the Digitone's own panel (the Launchpad never solos it): said once each time a solo appears; the mixer's solo pads show it in blue */
    a->solo_seen = solo;
}

void jlapp_set_mixer_writes(struct jlapp *a, int ok) { a->mix_writes = ok != 0; }
