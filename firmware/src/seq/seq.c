/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Keyboard and its layers, scale and chords, arpeggiator, note repeat, sequencer, recording and
 * transport. Runs in the audio ISR, once per CTL-sample block (events_block), and ends in
 * trk_note_on / trk_note_off / drum_on: engines never see where a note came from.
 *
 * Time: the transport clock of fx.c (clk_beat, clk_pos, in units of a sample at 1 BPM). Every track
 * reads its step from it (trk_grid): the step is the clock divided by the track's DIV, swung, modulo
 * its LEN. So the tracks, the click, the arp, the rolls and the song arranger never drift apart, a
 * tempo or DIV change plays at most one step a block, and a polymeter (any LEN) stays in phase.
 *
 * Four tracks: tracks 1..3 are synth parts (steps of up to 4 notes), track 4 the drum track (steps
 * of 16 lanes, one per white key). Each step note / lane has a level (ghost .. hard) and a ratchet
 * (x1..x4 hits in its step). The keys play the selected track; MIDI channels 1..3 play parts 1..3,
 * the DRUMS channel (GLO > DRUMS, default 10) the drum track, any other channel the selected track.
 *
 * Layers: a function button held turns the keys into something else (TE style: hold + touch):
 *   FX   punch-in effects (punch.c)       EDIT  erase that note / sound (while held, as it plays)
 *   ARP  note repeat (roll) at G_ROLL     SEQ   steps 1..16 (the UI: ui_layers.c)
 *   SCL  the key of the song (the UI)     GLO   mute / solo / tap tempo (the UI)
 * On the drum track OCT- / OCT+ held play (and record) ghost / hard hits. */
static const uint16_t SCALE_MASK[] = {
    0xFFF,                                   /* CHR */
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11),   /* MAJ */
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10),   /* MIN */
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10),   /* DOR */
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10),   /* MIX */
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 7) | (1 << 9),                          /* PEN */
    (1 << 0) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 10),                         /* MPEN */
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 11),   /* HARM */
    (1 << 0) | (1 << 1) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10),   /* PHRY */
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 6) | (1 << 7) | (1 << 9) | (1 << 11),   /* LYD */
    (1 << 0) | (1 << 1) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 8) | (1 << 10),   /* LOC */
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11),   /* MEL (ascending) */
    (1 << 0) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 7) | (1 << 10),              /* BLUES (minor) */
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 6) | (1 << 8) | (1 << 10),              /* WHOLE */
    (1 << 0) | (1 << 1) | (1 << 3) | (1 << 4) | (1 << 6) | (1 << 7) | (1 << 9) | (1 << 10), /* DIMHW */
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 8) | (1 << 9) | (1 << 11), /* DIMWH */
};
#define NSCALES (sizeof SCALE_MASK / sizeof SCALE_MASK[0])
#define SEQ_NONE 0xFFFFFFFFu

#define KB_SILENT 255u
static uint32_t kb_prev;
/* Felucca #137 (hugelton/Felucca v1.5.1 seq.c kb_boot_hold, GPL-3.0-only): set from power-on to the end of the splash
 * (main.c): the keys sound nothing, and one held across its end stays silent until it is let go and pressed again */
static volatile uint8_t kb_boot_hold;
/* per key: what its press started, so its release ends the same (whatever the layer or track is now) */
enum { KS_NONE, KS_NOTE, KS_DRUM, KS_ROLL, KS_ERASE, KS_FX, KS_UI, KS_MOD };   /* KS_MOD: a CHORD+ modifier */
static uint8_t kb_kind[27], kb_trk[27], kb_n[27], kb_nt[27][4];
static uint8_t kb_root[27];                    /* KS_NOTE: the key's own note (in chord mode the chord's root) */
static uint8_t kb_shown, kb_shown_n;           /* the lowest note the last key played, and a count of the keys played
                                                * (the UI's note name, bottom left: op_draw.c nn_post) */
static int8_t kb_oct[27];                      /* KS_NOTE: the octave buttons when the key went down (arp_add, #191) */
static uint8_t last_note = 60;
static uint8_t pen_n = 1, pen_note[4] = {60};   /* the last chord / note played: the SEQ layer writes it */
static int8_t pen_oct;                          /* song.octave when the pen was written (STEP entry follows OCT) */
static uint8_t pen_lane;                       /* the last drum lane played: the SEQ layer's lane */
static volatile uint8_t transport_req;   /* 1 start, 2 stop (from the UI) */
/* a save, or a write waiting for flash, held while the transport runs (STOP BEFORE SAVE, or written once stopped). With
 * LIVE_SAVE never, the erases going in short windows (hal/fm1_flash_slice.h) the audio keeps playing; unless the flash
 * part held one in a single window (no erase suspend: the audio silenced in it), then until the next start */
#if FELUCCA_LIVE_SAVE
#define SAVE_WAITS_PLAY() (live_save_off && (song.playing || transport_req))
/* the waiting writes (project.c sections_flush) while playing: one object a pass, the main loop between them */
#define LIVE_ONE() (song.playing || transport_req)
#define LIVE_SAVE_GAP_MS 250u
#else
#define SAVE_WAITS_PLAY() (song.playing || transport_req)
#endif
/* the TEMPO page's nudge (both UIs: ui/optimist/op_tempo.c, ui/sloop/ui_tempo.c): OCT- / OCT+ held nudge the clock a
 * few percent slower / faster (in 1/256: 10 = 3.9 %), back to 0 when let go; G_BPM never changes. Applied in
 * events_block to the internal clock only */
static volatile int8_t clk_nudge;
/* the NUDGE knob's jog (ui/optimist/op_tempo.c): each click moves the internal clock 1 ms, once (+: earlier, -: later).
 * The UI adds to clk_jog, events_block takes what it has not seen (clk_jog_seen): one writer each, no lock */
static volatile int8_t clk_jog;
static int8_t clk_jog_seen;
static int32_t clk_jog_u;                /* the jog not applied yet, in clock units (n x BPM); a step back only slows */
static uint32_t clk_jog_take(uint32_t adv)
{
    int8_t d = (int8_t)(clk_jog - clk_jog_seen);
    clk_jog_seen = (int8_t)(clk_jog_seen + d);
    if (!song.playing) {
        clk_jog_u = 0;
        return adv;
    }
    clk_jog_u += d * (int32_t)((uint32_t)FS * (uint32_t)song.g[G_BPM] / 1000u);
    if (clk_jog_u > 0) {
        adv += (uint32_t)clk_jog_u;
        clk_jog_u = 0;
    } else if (clk_jog_u < 0) {
        uint32_t back = (uint32_t)-clk_jog_u < adv ? (uint32_t)-clk_jog_u : adv;
        adv -= back;
        clk_jog_u += (int32_t)back;
    }
    return adv;
}
static volatile uint8_t panic_req;       /* bit per track: release every sounding note (preset / engine change) */

static uint32_t trk_index(const track_t *t) { return (uint32_t)(t - trk); }

#include "seq_mute.c"          /* the sequencer mutes: a track or a drum lane stops triggering (HOME held + a key on the mixer) */
#include "seq_midi.c"          /* the tracks' MIDI channels, MIDI OUT = SEQ, IN = CLOCK (SLOOP 2.4) */

static uint32_t scale_mask(const track_t *t)
{
    return SCALE_MASK[clamp(t->p[P_SCALE], 0, NSCALES - 1)];
}

/* ---------------------------------------------------------- layers --- */
enum { LY_PLAY, LY_FX, LY_ERASE, LY_ROLL, LY_STEP, LY_SCALE, LY_MIX, LY_SONG, LY_OPS,
#if FELUCCA_PATTERNS
       LY_PAT,                           /* LFO held: the patterns (ui/sloop/ui_pat.c) */
#endif
       LY_COUNT };
static uint32_t ly_bit[LY_COUNT];        /* the button (fm1_in.buttons bit) of each layer: the UI sets them */
/* LY_OPS (ENV held: the FM6 operator editor, ui_fm6.c) is a layer only while the selected track plays FM6
 * (the UI sets this once a frame); elsewhere ENV is a plain button that opens its pages */
static volatile uint8_t ly_ops_on;
static uint32_t dyn_bit[2];              /* OCT- / OCT+: ghost / hard on the drum track */
static uint8_t dyn_off;                  /* the TEMPO page is up (ui_tempo.c): OCT- / OCT+ held are its nudge, not ghost / hard */
/* a layer locked open (its button held + HOME tapped: ui_input.c), LY_PLAY = none: the keys and knobs
 * stay in it with the button let go, as if it were held */
static volatile uint8_t ly_lock = LY_PLAY;
static FASTI(seqev) uint32_t layer_buttons(void) { return fm1_in.buttons | (ly_lock != LY_PLAY ? ly_bit[ly_lock % LY_COUNT] : 0u); }
/* the layer the keys are in: the held function button (FX, EDIT, ARP, SEQ, SCL, GLO in that order),
 * else the locked one */
static uint32_t layer_now(void)
{
    uint32_t b = layer_buttons(), l;
    for (l = LY_FX; l < LY_COUNT; l++)
        if ((b & ly_bit[l]) && (l != LY_OPS || ly_ops_on))
            return l;
    return LY_PLAY;
}
/* the keys of the layers the UI handles (steps, key, mix): key k down / up, in order */
#define LKQ 16u
static volatile uint16_t lk_q[LKQ];
static volatile uint32_t lk_t[LKQ];                /* fm1_ms when each event was queued: a tap is judged by when the key went down and
                                                    * up, not by when a slow UI frame got to the events (op_step.c step_key) */
static volatile uint32_t lk_w, lk_r;
static void lk_push(uint32_t layer, uint32_t k, uint32_t down)
{
    if (lk_w - lk_r < LKQ) {
        lk_q[lk_w % LKQ] = (uint16_t)(layer << 8 | down << 7 | k);
        lk_t[lk_w % LKQ] = fm1_ms;
        RING_PUBLISH();
        lk_w++;
    }
}

/* ------------------------------------------------------------- keys --- */
/* the key layout of a synth part: note n (a key: 53 + k; MIDI in: the note received) -> the note it
 * plays (KB_SILENT: none); off: the octave (the panel's; MIDI: 0). WHITE (and chord mode): the white
 * notes walk the scale from C4 = the root, the black ones are silent; ALL (from Melodee d294fa0):
 * every note, white or black, one degree further (C4 = the root; out of range: silent); SNAP: every
 * note, rounded down into the scale; OFF: chromatic. TRANSPOSE on top. */
#if FELUCCA_QNT_SEQ
#define Q_IS_SNAP(q) ((q) == Q_SNAP || (q) == Q_SEQ)  /* QNT SEQ: the keys as SNAP (qnt_seq.c) */
#define Q_IS_WHITE(q) ((q) == Q_WHITE || (q) == Q_ALL)
#else
#define Q_IS_SNAP(q) ((q) == Q_SNAP)
#define Q_IS_WHITE(q) ((q) >= Q_WHITE)
#endif
static uint32_t scale_map(const track_t *t, int32_t n, int32_t off)
{
    static const int8_t DEGREE[12] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6};
    uint32_t all = t->p[P_QUANT] == Q_ALL;
    if (Q_IS_SNAP(t->p[P_QUANT]) && !t->p[P_CHORD]) {   /* SNAP: every key, rounded down to the scale (the old ON) */
        uint32_t mask = scale_mask(t), guard = 12;
        n += off + t->p[P_TRANS];
        while (guard-- && !((mask >> (uint32_t)((n - t->p[P_ROOT] + 120) % 12)) & 1u))
            n--;
        return (uint32_t)clamp(n, 0, 127);
    }
    if (Q_IS_WHITE(t->p[P_QUANT]) || t->p[P_CHORD]) {   /* WHITE / ALL (chords: WHITE unless ALL) */
        uint32_t mask = t->p[P_CHORD] && !t->p[P_SCALE] ? SCALE_MASK[2] : scale_mask(t), i;
        int32_t count = 0, degree = all ? n - 60 : DEGREE[n % 12], oct;
        if (degree < 0 && !all)
            return KB_SILENT;                         /* WHITE: a black key */
        /* C4 is the root. Walk scale degrees on successive white keys (ALL: every key), including
         * below C4; scales with 5, 6, 8 or 12 notes still have no duplicated degrees. */
        if (!all)
            degree += (n / 12 - 5) * 7;
        for (i = 0; i < 12u; i++)
            count += (mask >> i) & 1u;
        oct = degree / count;
        degree %= count;
        if (degree < 0) {
            degree += count;
            oct--;
        }
        for (i = 0; i < 12u; i++)
            if ((mask >> i) & 1u) {
                if (!degree)
                    break;
                degree--;
            }
        n = 60 + t->p[P_ROOT] + 12 * oct + (int32_t)i;
    }
    n += off + t->p[P_TRANS];
    if (all && (n < 0 || n > 127))
        return KB_SILENT;                             /* ALL: no repeated end notes */
    return (uint32_t)clamp(n, 0, 127);
}

/* a part that plays raw notes: the GM KIT sample set, SLICE (the engine it switches to) */
static FASTI(seqev) int kb_raw(const track_t *t)   /* (qseq_on's: RAM code with SEQ_RAM) */
{
#if FELUCCA_SLICE
    if (ENG_IS(ENGINES[t->eng_req % NENGINES], SLICE))
        return 2;
#endif
    return ENG_IS(ENGINES[t->eng_req % NENGINES], SAMPLE) && drum_set() >= 0 &&
           (uint32_t)t->p[P_E0] % SMP_NSETS == (uint32_t)drum_set();
}

#if FELUCCA_QNT_SEQ
#include "qnt_seq.c"           /* SCL > QNT SEQ: sequenced notes snap to the scale (from Felucca 1.0.1) */
#endif

/* key k on the drum track -> its lane (DLANE_NONE: none): drums.c lane_of_key (the Optimist UI: a black key's lane, the
 * white keys are steps; SLOOP's: a white key's); the Optimist UI with the ACCENT lane and DACC_KEY_ON (the UI's switch:
 * it shows the lane): its last upper key (F#, key 25: DACC_KEY) is the ACCENT lane (played: recorded, erased, rolled
 * as a lane, no sound) */
static uint32_t kb_drum_lane(uint32_t k)
{
#if FELUCCA_DRUM_ACCENT && DACC_KEY_ON
    if (k == DACC_KEY)
        return DRUM_ACC;
#endif
    return lane_of_key(k);
}
/* key k -> note on a synth part (KB_SILENT: none) */
static uint32_t kb_map(const track_t *t, uint32_t k)
{
    uint32_t raw;
    if (is_drum(t))
        return lane_of_key(k) < DRUM_LANES ? LANE_NOTE_OF(lane_of_key(k)) : KB_SILENT;
    raw = (uint32_t)kb_raw(t);
    if (raw == 1u)                                    /* GM KIT: lowest key = kick (C2), no scale */
        return (uint32_t)clamp(36 + 12 * song.octave + (int32_t)k, 0, 127);
#if FELUCCA_SLICE
    if (raw == 2u)                                    /* SLICE: lowest key = slice 0 (C4 + ROOT), no scale */
        return (uint32_t)clamp(SLC_BASE + t->p[P_ROOT] + 12 * song.octave + (int32_t)k, 0, 127);
#endif
    return scale_map(t, 53 + (int32_t)k, 12 * song.octave);
}
/* the keys of track t play through its scale: not the drum track, the GM KIT nor SLICE (their own maps) */
static int kb_scaled(const track_t *t) { return !is_drum(t) && !kb_raw(t); }
/* key k's note on a scaled track with the octave buttons at oct (KB_SILENT: none): QNT, ROOT, SCALE, TRN as they are
 * now. The keys (kb_map) and the notes a held or latched arp plays (arp_next, #191) */
static uint32_t kb_pitch(const track_t *t, uint32_t k, int32_t oct) { return FAST_CALL(seqev, scale_map)(t, 53 + (int32_t)k, 12 * oct); }

/* MIDI in -> note on a synth part: through the track's layout as the keys (note 60 = C4 = the root in
 * WHITE), without the panel's octave; OFF (no chord): the note as received (no TRANSPOSE, as before) */
static uint32_t midi_map(const track_t *t, uint32_t note)
{
    if ((t->p[P_QUANT] == Q_OFF && !t->p[P_CHORD]) || kb_raw(t))
        return note;
    return scale_map(t, (int32_t)note, 0);
}

/* chord mode (P_CHORD): the chord of the scale built on note n (in the scale; CHR: minor), into c[];
 * the notes it holds (<= 4, the most a step keeps) */
static const int8_t CHORD_DEG[6][4] = {
    {0, -1, -1, -1},                     /* OFF */
    {0, 2, 4, -1},                       /* TRIAD: 1 3 5 */
    {0, 2, 4, 6},                        /* 7TH: 1 3 5 7 */
    {0, 2, 6, 8},                        /* 9TH: 1 3 7 9 (the lo-fi / R&B voicing) */
    {0, 3, 4, -1},                       /* SUS4: 1 4 5 */
    {0, -1, -1, -1},                     /* POWER: 1 5 8 (semitones, below) */
};
static uint32_t chord_notes(const track_t *t, uint32_t n, uint8_t *c)
{
    uint32_t type = (uint32_t)clamp(t->p[P_CHORD], 0, 5), mask = t->p[P_SCALE] ? scale_mask(t) : SCALE_MASK[2];
    uint32_t k = 0, j;
    if (type == 5u) {
        static const uint8_t PW[3] = {0, 7, 12};
        for (j = 0; j < 3u; j++)
            if (n + PW[j] < 128u)
                c[k++] = (uint8_t)(n + PW[j]);
        return k;
    }
    for (j = 0; j < 4u && CHORD_DEG[type][j] >= 0; j++) {
        int32_t m = (int32_t)n, d = CHORD_DEG[type][j], guard = 48;
        while (d > 0 && guard--) {                       /* d scale degrees up */
            m++;
            if ((mask >> (uint32_t)((m - t->p[P_ROOT] + 120) % 12)) & 1u)
                d--;
        }
        if (m < 128)
            c[k++] = (uint8_t)m;
    }
    return k;
}

#if FELUCCA_CHORDPLUS
/* CHORD+ (SLOOP 2.4, isod89/sloop-fm1 v2.4 8d3823f seq.c, GPL-3.0-only; after HiChord / minichord): in chord mode
 * the black keys are modifiers. Held while a white key plays (or pressed while it is held: the chord changes under
 * the finger), they change its chord: F# flips its third (major <-> minor), G# adds the 7th, A# makes it sus4, C#
 * adds the 9th, D# inverts it (its lowest note an octave up); several at once combine; the 7th and 9th come from
 * the scale. SCL 2 VLEAD ON voices each chord nearest the last one played on the part. */
enum { CM_MINOR = 1, CM_SEVEN = 2, CM_SUS4 = 4, CM_NINE = 8, CM_INV = 16 };
static uint32_t chord_mod_of_key(uint32_t k)            /* key k's modifier (0: a white key) */
{
    switch ((53u + k) % 12u) {
    case 6: return CM_MINOR;                            /* F# */
    case 8: return CM_SEVEN;                            /* G# */
    case 10: return CM_SUS4;                            /* A# */
    case 1: return CM_NINE;                             /* C# */
    case 3: return CM_INV;                              /* D# */
    default: return 0;
    }
}
static uint8_t vl_prev[NPART][4], vl_n[NPART];          /* the last chord played on each part (voice leading) */
static uint32_t scale_up(const track_t *t, uint32_t n, uint32_t deg)   /* deg scale degrees above n */
{
    uint32_t mask = t->p[P_SCALE] ? scale_mask(t) : SCALE_MASK[2];
    int32_t m = (int32_t)n, guard = 48;
    while (deg > 0 && guard--) {
        m++;
        if ((mask >> (uint32_t)((m - t->p[P_ROOT] + 120) % 12)) & 1u)
            deg--;
    }
    return (uint32_t)m;
}
static void sort_notes(uint8_t *c, uint32_t n)
{
    uint32_t a, b;
    for (a = 1; a < n; a++)
        for (b = a; b > 0 && c[b - 1u] > c[b]; b--) {
            uint8_t x = c[b]; c[b] = c[b - 1u]; c[b - 1u] = x;
        }
}
/* the chord of white key n with the modifiers held, voiced (VLEAD); its notes (<= 4) into c[] */
static uint32_t chord_play_notes(track_t *t, uint32_t n, uint32_t mods, uint8_t *c)
{
    uint32_t k = chord_notes(t, n, c), j, type = (uint32_t)clamp(t->p[P_CHORD], 0, 5), part = trk_index(t);
    if (type != 5u && k >= 2u && mods) {                /* (POWER: the inversion only) */
        uint32_t third = scale_up(t, n, 2u);
        for (j = 0; j < k; j++) {
            if (c[j] == third && (mods & CM_SUS4))
                c[j] = (uint8_t)scale_up(t, n, 3u);     /* the 4th instead of the 3rd */
            else if (c[j] == third && (mods & CM_MINOR))
                c[j] = (uint8_t)(c[j] - n == 4u ? c[j] - 1u : c[j] - n == 3u ? c[j] + 1u : c[j]);
        }
        if ((mods & CM_SEVEN) && k < 4u) {
            uint32_t s7 = scale_up(t, n, 6u);
            for (j = 0; j < k && c[j] != s7; j++)
                ;
            if (j == k && s7 < 128u)
                c[k++] = (uint8_t)s7;
        }
        if (mods & CM_NINE) {
            uint32_t s9 = scale_up(t, n, 8u), s5 = scale_up(t, n, 4u);
            for (j = 0; j < k && c[j] != s9; j++)
                ;
            if (j == k && s9 < 128u) {
                if (k < 4u) {
                    c[k++] = (uint8_t)s9;
                } else {                                /* four already: the 9th for the 5th */
                    for (j = 0; j < k && c[j] != s5; j++)
                        ;
                    c[j < k ? j : k - 1u] = (uint8_t)s9;
                }
            }
        }
    }
    sort_notes(c, k);
    if (t->p[P_VLEAD] && part < NPART && vl_n[part] && k) {   /* the inversion and octave nearest the last chord */
        uint8_t best[4], cand[4];
        int32_t bcost = 0x7FFFFFFF, inv, oct;
        for (inv = 0; inv < (int32_t)k; inv++)
            for (oct = -1; oct <= 1; oct++) {
                int32_t cost = 0, ok = 1;
                for (j = 0; j < k; j++) {
                    int32_t v = c[j] + 12 * oct + (j < (uint32_t)inv ? 12 : 0);
                    if (v < 24 || v > 108)
                        ok = 0;
                    cand[j] = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
                }
                if (!ok)
                    continue;
                sort_notes(cand, k);
                for (j = 0; j < k; j++) {
                    int32_t d = (int32_t)cand[j] - vl_prev[part][j < vl_n[part] ? j : vl_n[part] - 1u];
                    cost += d < 0 ? -d : d;
                }
                if (cost < bcost) {
                    bcost = cost;
                    memcpy(best, cand, k);
                }
            }
        if (bcost != 0x7FFFFFFF)
            memcpy(c, best, k);
    }
    if ((mods & CM_INV) && k >= 2u && c[0] + 12u < 128u) {   /* an inversion: the lowest an octave up */
        c[0] = (uint8_t)(c[0] + 12u);
        sort_notes(c, k);
    }
    if (part < NPART) {
        memcpy(vl_prev[part], c, k);
        vl_n[part] = (uint8_t)k;
    }
    return k;
}
#endif

/* ------------------------------------------------------------- grid --- */
/* units an odd step starts late: the track's + the global SWING (MPC: 0 = 50 %, 100 = 75 %) */
static uint32_t swing_units(int32_t pct, uint32_t u)
{
    return (uint32_t)clamp(pct, 0, 100) * u / 200u;
}
/* the clock on the grid of DUR index div (core.h DUR_48: a step is that many 48ths of a beat, counted from the first beat, so a
 * dotted one keeps its place from one beat to the next), odd steps sw late: the step, units into it, its length */
static FASTI(seqev) uint32_t grid_at(uint32_t div, uint32_t sw, uint32_t *into, uint32_t *len)
{
    uint32_t d = DUR_48[div % DUR_N], tot = clk_beat * 48u + clk_pos / DUR_U48, abs = tot / d;
    uint32_t u = DUR_U48 * d, frac = (tot % d) * DUR_U48 + clk_pos % DUR_U48;
    if (abs & 1u) {                                      /* an odd step: sw late */
        if (frac < sw) {
            abs--;
            frac += u;
            *len = u + sw;
        } else {
            frac -= sw;
            *len = u - sw;
        }
    } else {
        *len = u + sw;
    }
    *into = frac;
    return abs;
}
/* swing is for the straight values of a beat or less (core.h DUR_SWING): off on the triplets and the dotted ones, where the odd steps
 * would change from one beat to the next, and on the long ones */
static uint32_t swings(uint32_t div) { return (DUR_SWING >> (div % DUR_N)) & 1u; }
static uint32_t trk_div(const track_t *t) { return (uint32_t)t->p[P_SDIV] % NDIV_STEP; }
static FASTI(seqev) uint32_t trk_grid(const track_t *t, uint32_t *into, uint32_t *len)
{
    uint32_t div = trk_div(t);
    return grid_at(div, swings(div) ? swing_units(t->p[P_SSWING] + song.g[G_SWING], div_units(div)) : 0u, into, len);
}
static FAST_OOL(seqev) uint32_t trk_len(const track_t *t) { return t->p[P_SLEN] > 0 ? (uint32_t)t->p[P_SLEN] : 1u; }
/* the per-track patterns (storage/sections/pat.c: every build with the log reads them) */
#define PAT_N 16u                                  /* slots a track */
#define PAT_NONE 0xFFu                             /* a scene's track: empty; no slot */
#define PAT_KEEP 0xFEu                             /* a scene's track: what it plays goes on */
#define PAT_STOP 0xFDu                             /* a launch: the track stops (no pattern) */
#define PAT_ALL 16u                                /* pat_users: every scene */
#if FELUCCA_PATTERNS
/* the step of grid step abs in t's pattern (len its LEN): from the step the pattern started on (pat.c launches) */
#define TRK_IDX(t, abs, len) (((abs) - (t)->org) % (len))
enum { PW_END, PW_BAR, PW_NOW };                   /* a launch: at the pattern's end, on the next bar, on the next step */
static uint8_t pat_cur[NTRK] = {0, 0, 0, 0};   /* each track's source: the slot it plays (pattern 1 from the start: issue 142, pat.c pat_home) */
static uint8_t pat_req[NTRK] = {PAT_NONE, PAT_NONE, PAT_NONE, PAT_NONE};   /* a launch waiting (PAT_STOP: stop) */
static uint8_t pat_when[NTRK];
static uint32_t pat_bar[NTRK];                     /* the bar a PW_BAR launch was asked in */
static volatile uint8_t pat_staged;                /* tracks whose launched pattern waits in the stage (pat.c) */
/* (pat.c, the audio ISR: set there; a host test without the storage has none, and nothing staged) */
static uint32_t (*pat_switch)(track_t *t, uint32_t abs, uint32_t len);
#else
#define TRK_IDX(t, abs, len) ((abs) % (len))
#endif
/* the ONE place a track's step comes from the transport grid (the playing step, the recording and motion targets, the lookahead).
 * The loop (the Launchpad's block selector; runtime, never saved): t->lp_start / lp_len, in STEPS, lp_len 0 = the whole pattern.
 * trk_loop: the steps the track cycles through, from the returned first one, *n of them: the range cut to the length (a loop past
 * the end plays nothing outside the pattern); no loop: 0, trk_len. trk_idx: the step of t that grid step abs plays, in the loop, from
 * the loop's top at the pattern's own phase; trk_next: the step played after step idx (the loop's top after its last); trk_top: the
 * step a pass of the loop starts on */
static FASTI(seqev) uint32_t trk_loop(const track_t *t, uint32_t *n)
{
    uint32_t len = trk_len(t), lo = t->lp_start, ln = t->lp_len;
    if (!ln || lo >= len) {
        *n = len;
        return 0;
    }
    *n = ln < len - lo ? ln : len - lo;
    return lo;
}
static FASTI(seqev) uint32_t trk_top(const track_t *t)
{
    uint32_t n;
    return trk_loop(t, &n);
}
static FASTI(seqev) uint32_t trk_idx(const track_t *t, uint32_t abs)
{
    uint32_t n, lo = trk_loop(t, &n);
    return lo + TRK_IDX(t, abs, n);
}
static FASTI(seqev) uint32_t trk_next(const track_t *t, uint32_t idx)
{
    uint32_t n, lo = trk_loop(t, &n);
    if (!lo && n == trk_len(t))
        return (idx + 1u) % n;                      /* (no loop: as ever, whatever idx) */
    return idx >= lo && idx + 1u < lo + n ? idx + 1u : lo;
}
/* the loop as `n` steps from step `first` (n 0, or all of the pattern: no loop; a first past the length: nothing changes; a range past the end is cut); main loop only */
static void trk_loop_steps(track_t *t, uint32_t first, uint32_t n)
{
    uint32_t len = trk_len(t);
    if (!n || (first == 0u && n >= len)) {
        fm1_irq_off();
        t->lp_len = 0;
        fm1_irq_on();
        return;
    }
    if (first >= len)
        return;
    if (n > len - first)
        n = len - first;
    fm1_irq_off();
    t->lp_start = (uint8_t)first;
    t->lp_len = (uint8_t)n;
    fm1_irq_on();
}
/* the loop now, in steps (what the Launchpad shows); 0 for no loop (the whole pattern plays), else its length with *first set */
static uint32_t trk_loop_range(const track_t *t, uint32_t *first)
{
    uint32_t n, lo = trk_loop(t, &n);
    *first = lo;
    return !lo && n == trk_len(t) ? 0u : n;
}
/* the pattern becomes `len` steps long, the new ones empty (a loop stays as it is); no shorter than it is, no longer than NSTEP. Main loop only */
static void trk_lengthen(track_t *t, uint32_t len)
{
    uint32_t old = trk_len(t), i, l;
    if (len <= old || len > NSTEP)
        return;
    fm1_irq_off();
    for (i = old; i < len; i++) {
        if (is_drum(t))
            for (l = 0; l < DRUM_LANES; l++)
                dstep_clr(&t->dstep[i], l);
        else {
            t->step[i].n = 0;
            t->step[i].time = ST_REST;
        }
    }
    t->p[P_SLEN] = (int16_t)len;
    fm1_irq_on();
}
/* the loop ends with what it was set for: a new pattern, a song section, a project, a length that left it past the end (the ISR) */
static FASTI(seqev) void trk_loop_drop(track_t *t) { t->lp_len = 0; }
static FASTI(seqev) void trk_loop_fit(track_t *t)             /* (the ISR, each step: the length went under the loop's first page: the loop is gone) */
{
    if (t->lp_len && (uint32_t)t->lp_start >= trk_len(t))
        trk_loop_drop(t);
}
#include "auto.h"             /* the automation store's types (the storage reads its forms in every build) */
#include "ngate.h"            /* each note's own end: in the steps here, as events in the stored forms */
#if FELUCCA_AUTO
#include "auto.c"             /* the automation store: motion, locks, nudges, fills, chance (phase 3) */
#else
#define STEP_MUTED_SYN(t) 0   /* (no store: no muted note, auto.h AUTO_MUTE) */
#define STEP_MUTED_LANES(t) 0u
#endif
#include "../drums/lane_play.c"   /* the drum lanes at the hit: their automation and LFOs (drum_edit.c dl_ofs_play) */

/* ------------------------------------------------------------- undo --- */
/* the patterns' undo / redo: one level, or a history of many (FELUCCA_UNDO_HISTORY): undo.c. The note generators'
 * ON states (gen.c, below) go with a track's pattern: WRITE turns its slot OFF, one undo brings both back */
#ifndef GEN_BUILT
#define GEN_BUILT FELUCCA_GENS                  /* (the Optimist UI's pages set them) */
#endif
#if GEN_BUILT
static uint32_t gen_on_mask(uint32_t k);
static void gen_on_put(uint32_t k, uint32_t m);
#endif
#include "undo.c"

/* ------------------------------------------------------- recording --- */
/* key to ear, in samples: the key's debounce (~3 ms) and the audio out buffer (HALF_FRAMES to
 * 2 x HALF_FRAMES, ~9 ms on average). A note played in time with what the player hears reaches
 * the sequencer this much later than the sound it was played to: recording takes it back. */
#define REC_LAT 512u

/* the step a note played now goes into (as heard: REC_LAT earlier): the one playing, or the next one
 * when it is past the middle of the playing one; *later: it has not played yet (it must not sound twice) */
static uint32_t rec_target(const track_t *t, uint32_t *later)
{
    uint32_t into, slen, abs = trk_grid(t, &into, &slen), half = slen / 2u, lat = REC_LAT * (uint32_t)song.g[G_BPM];
    if (into > half + (lat < half ? lat : half))
        abs++;
    *later = abs != t->seq_abs;
    return abs;
}

/* note into synth step idx (overdub: a step that holds notes gets this one added, a chord of up to 4;
 * when full, the last note is replaced; MONO / LEGATO / UNISON parts keep one note per step) */
/* a step takes several notes: POLY, or the arp on (the user, 2026-10-21: a chord played into a MONO part with the arp on is the arp's
 * to walk, not one note a step); MONO / LEGATO / UNISON without the arp: one note a step, unless REC_PLAIN (every note is kept,
 * an engine that is mono by nature, ACID, excepted) */
#define rec_poly(t) ((t)->p[P_VOICE] == V_POLY || ((t)->p[P_AMODE] && !is_drum(t)) || (FELUCCA_REC_PLAIN && !ENGINES[(t)->engine]->legato))
static void step_add(track_t *t, uint32_t idx, uint32_t note, uint32_t vel, uint32_t lvl, uint32_t rat)
{
    step_t *s = &t->step[idx];
    uint32_t k, conv = 0;
    if (s->time == ST_TIE && !t->rh_n && rec_poly(t) && !is_drum(t)) {  /* played into the middle of a long note (not one this take is holding): it goes on, only this note is touched (the user, 2026-10-21) */
        uint32_t len = trk_len(t), j = idx, g = 0;
        do
            j = (j + len - 1u) % len;
        while (++g < len && t->step[j].time == ST_TIE);
        if (t->step[j].time == ST_NOTE && t->step[j].n && !t->step[j].rat) {
            const step_t *h = &t->step[j];
            step_t ns;
            memset(&ns, 0, sizeof ns);
            ns.time = ST_NOTE;
            ns.flags = SF_CARRY;                    /* (the notes sounding go on through it, not struck again) */
            ns.vel = h->vel;
            for (k = 0; k < h->n && k < 4u; k++)
                if (!h->ngate[k] && h->note[k] != note)   /* (one with an end of its own ended there; the same note: struck again) */
                    ns.note[ns.n++] = h->note[k];
            if (ns.n) {
                *s = ns;
                conv = 1;
            }
        }
    }
    if (s->time != ST_NOTE || !s->n || !rec_poly(t)) {
        s->n = 0;                                   /* a fresh step */
        s->flags = 0;
        s->vel = 0;
        s->lvl = 0;
        s->rat = 0;
        memset(s->ngate, 0, sizeof s->ngate);
    }
    for (k = 0; k < s->n && s->note[k] != note; k++)
        ;
    if (k == s->n) {
        if (s->n < 4u)
            s->n++;
        k = s->n - 1u;
        s->note[k] = (uint8_t)note;
    }
    s->ngate[k] = (uint8_t)(conv ? 127u : 0u);      /* (its end: the step's GATE, a note's own end set later; in a long note's step: this step's end, the long one goes on) */
    s->lvl = (uint8_t)((s->lvl & ~(3u << (2u * k))) | (lvl & 3u) << (2u * k));
    s->rat = (uint8_t)((s->rat & ~(3u << (2u * k))) | (rat & 3u) << (2u * k));
    s->time = ST_NOTE;
    if (vel > s->vel)
        s->vel = (uint8_t)vel;
}

#if FELUCCA_PLOCK
/* The length of a live-recorded note, kept as a GATE lock on its last step (the automation store: no new parameter,
 * nothing new saved). The TIE steps keep the whole steps; the lock the rest: a NOTE step plays GATE / 128 of a step,
 * the last TIE of a chain slen / 2 + GATE / 128 of one (seq_step), so a note held r units into its last step L locks
 *   L a NOTE: g = r x 128 / slen (1 .. 127)        L a TIE: g = (r - slen / 2) x 128 / slen (1 .. 64)
 * (a TIE's note ends at the next step anyway: a REST or a note there releases it, so 64 is its whole step). So a note
 * and k TIEs play k + 0.5 .. k + 1 steps, a NOTE alone up to 1: in the gaps the nearer one (rec_release keeps a TIE
 * from a quarter into it, not the middle; 1.4 plays 1.5, 2.1 plays 2). Within REC_GATE_NEAR of the track's GATE: no
 * lock (and a stale one on that step goes). Never on a ratchet step, never on a step that held notes before (overdub:
 * the locks of the notes already there stay as they are). Every input (keys, MIDI, BLE MIDI) and the free take.
 * The length runs from the start of the note's step (where it was quantised to) to the release, as heard. */
#define REC_LEGATO_JOIN 1    /* a held note cut by the next note (MONO / LEGATO; POLY: rec_carry) locks 127: joins it */
#define REC_GATE_NEAR 4      /* (GATE points) */
/* REC QUANTIZE OFF (G_RECQ 0, the TEMPO screen's second page): the lengths kept here, the starts as nudges (MICRO:
 * rec_nudge); ON (the default): the notes snap to the grid and whole steps, as before this */
#define rec_exact() (!song.g[G_RECQ])
#if FELUCCA_MICRO
/* a note recorded into grid step abs (rec_target) of track t: its start as heard, kept as step idx's nudge (1/64 of a
 * step, MICRO_MIN .. MICRO_MAX: half a step either way, as far as rec_target moves a note); -> the nudge */
static int32_t rec_nudge(track_t *t, uint32_t idx, uint32_t abs)
{
    uint32_t into, slen, gabs = trk_grid(t, &into, &slen), lat = REC_LAT * (uint32_t)song.g[G_BPM];
    int32_t u = (int32_t)(slen >> 6), e, m;
    if (u <= 0)
        return 0;
    lat = lat < slen / 2u ? lat : slen / 2u;
    e = (int32_t)into - (int32_t)lat - (gabs != abs ? (int32_t)slen : 0);   /* (recorded ahead: before its step) */
    m = clamp((e + (e < 0 ? -u / 2 : u / 2)) / u, MICRO_MIN, MICRO_MAX);
    (void)step_micro_set(t, idx, m);                /* (0: none; the list full: on the grid) */
    return step_micro(t, idx);
}
#endif
/* step L of track t plays its note at GATE g (own: the step is the recorded note's alone) */
static void rec_gate_set(track_t *t, uint32_t L, int32_t g, uint32_t own)
{
    const step_t *s = &t->step[L % NSTEP];
    int32_t base = auto_patch(t, P_SGATE), d;
    if (!own || s->time == ST_REST || (s->time == ST_NOTE && s->rat))
        return;
    g = clamp(g, 1, 127);
    d = g - base;
    if (d <= REC_GATE_NEAR && d >= -REC_GATE_NEAR)
        lock_drop(t, L % NSTEP, P_SGATE);           /* plays at the track's GATE */
    else
        (void)lock_set(t, L % NSTEP, P_SGATE, g);   /* (the list full: the GATE plays, as before) */
}
/* ... held r units into it (slen: a step) */
static void rec_gate(track_t *t, uint32_t L, int32_t r, uint32_t slen, uint32_t own)
{
    int32_t u = (int32_t)(slen >> 7);               /* (units per GATE point) */
    if (u <= 0)
        return;
    if (t->step[L % NSTEP].time == ST_TIE) {
        r -= (int32_t)(slen / 2u);
        r = r < 64 * u ? r : 64 * u;                /* (its whole step: the next one ends it) */
    }
    rec_gate_set(t, L, r / u, own);
}
/* the hold of track t ends: its last step (grid step rh_start_abs + rh_ties) as long as r units, or (cut) joined to
 * the next note */
static void rec_len_end(track_t *t, int32_t r, uint32_t slen, int cut)
{
    uint32_t L = trk_idx(t, t->rh_start_abs + t->rh_ties), own = t->rh_ties ? 1u : t->rh_own;
    if (!rec_exact())
        return;                                     /* REC QUANTIZE ON: whole steps, as ever */
    if (!t->rh_ties)
        r -= (int32_t)(slen / 64u) * t->rh_nudge;   /* (the NOTE sounds from its nudge: micro_units) */
    if (cut)
        rec_gate_set(t, L, REC_LEGATO_JOIN ? 127 : 0, REC_LEGATO_JOIN ? own : 0u);
    else
        rec_gate(t, L, r, slen, own);
}
#endif

/* live recording into a synth part: the nearest step (rec_target). Held on: each further step the
 * sequencer enters while the note is held becomes a TIE (rec_hold), up to the pattern length and
 * never over a step with notes (overdub keeps them); a release before the middle of the last one
 * puts that step back (rec_release), so a short note stays one step. A note recorded into another
 * step ends the hold before (the step model ties the notes of one step only). With PLOCK the time
 * held into the last step is kept too (rec_len_end).
 * POLY: notes played over each other keep their own lengths. A note recorded into another step while notes are held
 * (or held into a step with notes, overdub) makes that step a chord of them all, SF_CARRY: the held ones go on through
 * it, not struck again (seq_step). A held note up while others started in another step are still down ends at the
 * nearest step start: from there a carry step of the rest (rec_drop). MONO / LEGATO / UNISON (one note a step): the
 * held note ends where the next one starts, joined to it, as heard live. */
/* step abs of the grid must not strike note: it sounds already (from its key) */
static void rec_skip(track_t *t, uint32_t abs, uint32_t note)
{
    uint32_t k;
    if (t->rskip_abs != abs)
        t->rskip_n = 0;
    t->rskip_abs = abs;
    for (k = 0; k < t->rskip_n && t->rskip[k] != note; k++)
        ;
    if (k == t->rskip_n && t->rskip_n < 4u)
        t->rskip[t->rskip_n++] = (uint8_t)note;
}
/* the recorded notes still held go on through step idx (grid step abs) of track t: they join its notes, SF_CARRY.
 * skip: it plays next (they sound from their keys: not struck there). -> 0: not POLY, a ratchet step or no room
 * (4 notes): the hold ends before it, as in MONO */
static int rec_carry(track_t *t, uint32_t idx, uint32_t abs, int skip)
{
    step_t *s = &t->step[idx];
    uint32_t i, k, n = s->time == ST_NOTE ? s->n : 0u;
    if (!rec_poly(t) || (n && s->rat))
        return 0;
    for (i = 0; i < t->rh_n; i++) {
        for (k = 0; k < n && s->note[k] != t->rh_note[i]; k++)
            ;
        if (k < n)
            return 0;                               /* (there already: that one is struck there, as before) */
    }
    if (n + t->rh_n > 4u)
        return 0;
    if (!n) {
        memset(s, 0, sizeof *s);
        s->time = ST_NOTE;
    }
    for (i = 0; i < t->rh_n; i++) {
        for (k = 0; k < s->n && s->note[k] != t->rh_note[i]; k++)
            ;
        if (k == s->n)
            s->ngate[s->n] = 0, s->note[s->n++] = t->rh_note[i];   /* (level NORM, no ratchet: struck only where a
                                                                        * loop starts; no own end) */
        if (skip)
            rec_skip(t, abs, t->rh_note[i]);
    }
    s->flags |= SF_CARRY;
    return 1;
}
/* the held notes' last step is now step idx (grid step abs): a hold of its own from there */
static void rec_restart(track_t *t, uint32_t idx, uint32_t abs, uint32_t own)
{
    t->rh_start = (uint8_t)idx;
    t->rh_start_abs = abs;
    t->rh_own = (uint8_t)own;
    t->rh_ties = 0;
    t->rh_nudge = 0;
    t->rh_drop = 0;
}
/* the last note recorded (the UI's STEP picks it, op_step.c step_tick): its track, step and pitch; rec_last_n counts */
static volatile uint8_t rec_last_n, rec_last_trk, rec_last_at, rec_last_note;
static void rec_last_set(const track_t *t, uint32_t idx, uint32_t note)
{
    rec_last_trk = (uint8_t)(t - trk), rec_last_at = (uint8_t)idx, rec_last_note = (uint8_t)note;
    rec_last_n++;
}
static void rec_note(track_t *t, uint32_t note, uint32_t vel, uint32_t rat, int hold)
{
    uint32_t later, abs = rec_target(t, &later), idx = trk_idx(t, abs), k;
    uint32_t had = (t->step[idx].time == ST_NOTE && t->step[idx].n) || (t->step[idx].time == ST_TIE && !t->rh_n && rec_poly(t));   /* (overdub: notes there already, or a long note's tie) */
    uint32_t over = hold && t->rh_n && t->rh_start != idx, carry = 0;   /* notes held, this one in another step */
    undo_mark(t, UNDO_REC(t));
    if (over && t->rh_ties && abs == t->rh_start_abs + t->rh_ties)
        t->rh_ties--;                               /* (this one goes into their last TIE: the step before is) */
    step_add(t, idx, note, vel, vel_lvl(vel), rat);
    rec_last_set(t, idx, note);
    if (over)
        carry = (uint32_t)rec_carry(t, idx, abs, (int)later);   /* POLY: they go on through this one's step */
    if (over && !carry && ENGINES[t->engine]->legato) {   /* played over a held note: live it slid (ACID's legato), */
        step_t *prev = &t->step[trk_idx(t, t->rh_start_abs + t->rh_ties)];   /* so the step before slides into this */
        if (prev->time != ST_REST && prev != &t->step[idx])
            prev->flags |= SF_SLIDE;
    }
#if FELUCCA_PLOCK
    if (over && !carry)
        rec_len_end(t, 0, 0, 1);                    /* a held note cut by this one: joins it */
#endif
    t->seq_active = 1;
    if (later)                                      /* it sounds now: the step must not trigger it again */
        rec_skip(t, abs, note);
    if (!hold)
        return;
    if (!t->rh_n || t->rh_start != idx) {           /* a new hold (one in another step ends, or goes on in it) */
        if (!carry)
            t->rh_n = 0, t->rt_m = 0;
        rec_restart(t, idx, abs, !had);
#if FELUCCA_PLOCK && FELUCCA_MICRO
        if (rec_exact() && !had)                    /* REC QUANTIZE OFF: its start as played (own steps only) */
            t->rh_nudge = (int8_t)rec_nudge(t, idx, abs);
#endif
    }
    for (k = 0; k < t->rh_n && t->rh_note[k] != note; k++)
        ;
    if (k == t->rh_n && t->rh_n < 4u) {
        t->rh_at[t->rh_n] = (uint8_t)idx;
        t->rh_note[t->rh_n++] = (uint8_t)note;      /* a chord: held until its last key is up */
    }
}

/* live recording into the drum track: lane, level, ratchet */
static void rec_hit(track_t *t, uint32_t lane, uint32_t lvl, uint32_t rat)
{
    uint32_t later, abs = rec_target(t, &later);
    undo_mark(t, UNDO_REC(t));
    dstep_set(&t->dstep[trk_idx(t, abs)], lane, lvl, rat);
    rec_last_set(t, trk_idx(t, abs), lane);
    t->seq_active = 1;
    if (later) {
        if (t->rskip_abs != abs)
            t->rskip_lanes = 0;
        t->rskip_abs = abs;
        t->rskip_lanes |= (uint16_t)(1u << lane);
    }
}

/* the sequencer enters step idx (before playing it): a recorded note still held ties into it */
static FAST(seq) void rec_hold(track_t *t, uint32_t idx, uint32_t len, uint32_t abs)
{
    step_t *s;
    uint32_t had, k;
    if (!t->rh_n)
        return;
    if (!((song.rec >> trk_index(t)) & 1u) || t->rh_ties + 1u >= len) {
        t->rh_n = 0;                                /* disarmed, or the whole pattern is this note */
#if FELUCCA_PLOCK
        {
            uint32_t into, slen;
            (void)trk_grid(t, &into, &slen);
            FAST_CALL(seqev, rec_len_end)(t, (int32_t)slen, slen, 0); /* (held through its last step) */
        }
#endif
        return;
    }
    if (idx == t->rh_start)
        return;                                     /* (recorded ahead into the step now starting) */
    s = &t->step[idx];
    had = s->time == ST_NOTE && s->n;
    for (k = 0; k < t->rh_n && t->rh_at[k] != idx; k++)
        ;
    if (k < t->rh_n) {                              /* (round the pattern to where one of them started) */
        t->rh_n = 0;
#if FELUCCA_PLOCK
        FAST_CALL(seqev, rec_len_end)(t, 0, 0, 1);
#endif
        return;
    }
    if ((t->rh_drop || had) && FAST_CALL(seqev, rec_carry)(t, idx, abs, 1)) {
        rec_restart(t, idx, abs, !had);             /* POLY: one went up (rec_drop), or a step with notes: */
        return;                                     /* they go on through it (its notes struck, theirs not) */
    }
    if (had) {
        t->rh_n = 0;                                /* a step with notes: the hold ends before it */
#if FELUCCA_PLOCK
        FAST_CALL(seqev, rec_len_end)(t, 0, 0, 1);                    /* (and joins that note) */
#endif
        return;
    }
    FAST_SET(seqev, t->rh_bak, *s);
    t->rh_last = (uint8_t)idx;
    t->rh_last_abs = abs;
    t->rh_ties++;
    memset(s, 0, sizeof *s);
    s->time = ST_TIE;
}

/* note x of step s goes (its level and ratchet bits with it) */
static void step_del(step_t *s, uint32_t x)
{
    uint32_t i, k = 0, lv = 0, rt = 0;
    for (i = 0; i < s->n; i++)
        if (s->note[i] != x) {
            lv |= ((s->lvl >> (2u * i)) & 3u) << (2u * k);
            rt |= ((s->rat >> (2u * i)) & 3u) << (2u * k);
            s->ngate[k] = s->ngate[i];
            s->note[k++] = s->note[i];
        }
    s->n = (uint8_t)k;
    s->lvl = (uint8_t)lv;
    s->rat = (uint8_t)rt;
    for (; k < 4u; k++)
        s->ngate[k] = 0;
}
/* how long note k of NOTE step idx of track t sounds, in 1/128 steps: through the TIEs after it and the carry steps
 * (SF_CARRY) that name it, to its own end there (ngate), else that last step's end. The displays' one measure of a
 * note (the Optimist UI's STEP card LENGTH and piano roll; the web editor's noteSpan is the same walk) */
static uint32_t note_span(const track_t *t, uint32_t idx, uint32_t k)
{
    uint32_t len = trk_len(t), j = idx % len, n = 0, x = t->step[j].note[k & 3u], guard, i, c;
    for (guard = 0; guard < len; guard++) {
        const step_t *s = &t->step[j];
        uint32_t g = ngate_of(s, k);
        if (g)
            return n * 128u + g;
        for (i = 1; n + i < len && t->step[(j + i) % len].time == ST_TIE; i++)
            ;
        n += i;
        s = &t->step[(j + i) % len];
        if (n >= len || s->time != ST_NOTE || !(s->flags & SF_CARRY) || s->rat)
            return n * 128u;
        for (c = 0; c < s->n && s->note[c] != x; c++)
            ;
        if (c == s->n)
            return n * 128u;
        j = (j + i) % len;
        k = c;
    }
    return len * 128u;
}
/* POLY: held note x, started in step at, is up while others are still down: it ends at the nearest step start (the
 * key-to-ear latency taken back), the rest go on from there. One started with it (a chord): held until its last key */
static void rec_drop(track_t *t, uint32_t x, uint32_t at)
{
    uint32_t i, into, slen, abs, lat;
    for (i = 0; i < t->rh_n && t->rh_at[i] == at; i++)
        ;
    if (i == t->rh_n || !rec_poly(t))
        return;
    abs = trk_grid(t, &into, &slen);
    lat = REC_LAT * (uint32_t)song.g[G_BPM];
    lat = lat < slen / 2u ? lat : slen / 2u;
    if (into >= slen / 2u + lat) {
        t->rh_drop = 1;                             /* the next step carries the rest */
    } else if (t->rh_ties && abs == t->rh_last_abs && t->step[t->rh_last].time == ST_TIE) {
        (void)rec_carry(t, t->rh_last, abs, 0);     /* their last TIE carries the rest (it plays already) */
        rec_restart(t, t->rh_last, abs, 1);
    } else if (!t->rh_ties && abs == t->rh_start_abs && at != t->rh_start && t->rh_own) {
        step_del(&t->step[t->rh_start], x);         /* carried into the step playing: it ends before it */
    } else {
        t->rh_drop = 1;                             /* (started in it: one step at least) */
    }
}
#if FELUCCA_PLOCK && FELUCCA_AUTO
/* POLY, REC QUANTIZE OFF: a note up while others are still down ends at its own time (seq/ngate.h: ngate, an end of
 * its own in the step where it ends). The step must name it: a TIE there (the held notes' last step) becomes a carry
 * step of the notes sounding, which plays as the TIE did. Its key-to-ear latency taken back, within that step (a
 * release in its first ~10 ms: just after its start). The next step carries the rest without it (rh_drop): a build
 * without own ends ends it there, at the step. A chord's keys (D3): one up more than 1/8 of a step before the last key
 * of its chord keeps its own end, the others end with that last key (rec_chord_end). Anything else (QUANTIZE ON, MONO,
 * a ratchet step, no room, the list full): the step ends of rec_drop, as before */
#define REC_CHORD_NEAR 16u   /* 1/8 of a step, in 1/128 */
static int rec_step_has(const step_t *s, uint32_t x)
{
    uint32_t k;
    for (k = 0; k < s->n && s->note[k] != x; k++)
        ;
    return s->time == ST_NOTE && k < s->n;
}
/* note x's own end g (1..127) in step L: -> its slot there, -1 not kept (a ratchet step, x not there, 4 notes in a TIE
 * that would become a carry step, or no room in the track's list for one more event: AUTO_MAX) */
static int rec_note_end(track_t *t, uint32_t L, uint32_t x, uint32_t g, int fresh)
{
    step_t *s = &t->step[L % NSTEP];
    uint32_t k, i;
    if (fresh && AL(t)->n + ngate_count(t->step) >= AUTO_MAX)
        return -1;                                  /* (the stored list could not keep it: the step's end) */
    if (s->time == ST_TIE) {
        if (t->rh_n >= 4u)
            return -1;
        memset(s, 0, sizeof *s);
        s->time = ST_NOTE;
        s->flags = SF_CARRY;                        /* (every note sounding: plays as the TIE) */
        for (i = 0; i < t->rh_n; i++)
            s->note[s->n++] = t->rh_note[i];
        s->note[s->n++] = (uint8_t)x;
    }
    if (s->time != ST_NOTE || s->rat)
        return -1;
    for (k = 0; k < s->n && s->note[k] != x; k++)
        ;
    if (k == s->n)
        return -1;
    s->ngate[k] = (uint8_t)clamp((int32_t)g, 1, 127);
    return (int)k;
}
/* where a key of track t is up now: the grid step abs, its end in it g (1/128, 1..127) and pos (1/128 steps of the
 * grid), the key-to-ear latency taken back; *prev: that end is in the step before abs (g, pos there) */
static uint32_t rec_up_at(const track_t *t, uint32_t *g, uint32_t *pos, uint32_t *prev)
{
    uint32_t into, slen, abs = trk_grid(t, &into, &slen), lat = REC_LAT * (uint32_t)song.g[G_BPM];
    int32_t u = (int32_t)(slen >> 7), r;
    lat = lat < slen / 2u ? lat : slen / 2u;
    r = (int32_t)into - (int32_t)lat;
    *prev = r < 0;
    if (r < 0)
        r += (int32_t)slen;                         /* (in the step before) */
    *g = u ? (uint32_t)clamp(r / u, 1, 127) : 64u;
    *pos = (abs - *prev) * 128u + *g;
    return abs;
}
/* entry i of the chord ends (rec_chord_end): with the last key of its chord, which ends in step L at g (0: the step's
 * end, the hold's last step) */
static void rec_chord_share(track_t *t, uint32_t i, uint32_t L, uint32_t g)
{
    uint32_t y = t->rt_note[i], Ly = t->rt_l[i], k;
    step_t *a = &t->step[Ly % NSTEP], *b = &t->step[L % NSTEP];
    for (k = 0; k < a->n && a->note[k] != y; k++)
        ;
    if (k == a->n)
        return;
    if (Ly == L) {
        a->ngate[k] = (uint8_t)g;                   /* (the same step: the same end) */
        return;
    }
    if (trk_next(t, Ly) != L || b->rat)
        return;                                     /* (further: its own end stays) */
    if (b->time == ST_TIE) {
        a->ngate[k] = 0;                            /* (the TIE takes it on, to the last key's end) */
        return;
    }
    if (b->time != ST_NOTE || !(b->flags & SF_CARRY) || b->n >= 4u)
        return;
    a->ngate[k] = 0;                                /* it goes on into L (the carry step after it) */
    for (k = 0; k < b->n && b->note[k] != y; k++)
        ;
    if (k == b->n)
        b->ngate[b->n] = 0, b->note[b->n++] = (uint8_t)y;
    b->ngate[k] = (uint8_t)g;
}
/* key x of the chord started in step at is up (its end g in step L, at pos; fin: the last key of the hold, which ends
 * at the hold's last step L, g 0). Its chord's keys up before within 1/8 of a step end with it, when it is the chord's
 * last; while keys of the chord are still down it waits for them (rt_*) */
static void rec_chord_end(track_t *t, uint32_t x, uint32_t at, uint32_t L, uint32_t g, uint32_t pos)
{
    uint32_t i, held = 0;
    for (i = 0; i < t->rh_n; i++)
        held |= t->rh_at[i] == at;
    for (i = 0; i < 4u; i++) {
        int32_t d = (int32_t)(pos - t->rt_pos[i]);
        if (!((t->rt_m >> i) & 1u))
            continue;
        if (d < 0 || d > (int32_t)REC_CHORD_NEAR)
            t->rt_m &= (uint8_t)~(1u << i);         /* (too long ago: its own end stays) */
        else if (t->rt_at[i] == at && !held) {
            rec_chord_share(t, i, L, g);
            t->rt_m &= (uint8_t)~(1u << i);
        }
    }
    if (!held)
        return;
    for (i = 0; i < 4u && ((t->rt_m >> i) & 1u); i++)
        ;
    if (i < 4u) {
        t->rt_m |= (uint8_t)(1u << i);
        t->rt_note[i] = (uint8_t)x;
        t->rt_at[i] = (uint8_t)at;
        t->rt_l[i] = (uint8_t)L;
        t->rt_pos[i] = pos;
    }
}
/* held note x (started in step at) up while others are still down: -> 1 it ends at its own time, 0 not (rec_drop) */
static int rec_own_end(track_t *t, uint32_t x, uint32_t at)
{
    uint32_t g, pos, abs, L, P, tie, prev;
    if (!rec_poly(t) || !rec_exact())
        return 0;
    abs = rec_up_at(t, &g, &pos, &prev);
    if (abs != t->rh_start_abs + t->rh_ties)
        return 0;                                   /* (its step is not the hold's last one: recorded ahead) */
    L = trk_idx(t, abs);
    P = trk_idx(t, abs - 1u);
    if (prev && t->rh_ties && rec_note_end(t, P, x, g, 1) >= 0) {
        t->rh_drop = 1;                             /* (up just after a step started: it ended in the TIE or the */
        rec_chord_end(t, x, at, P, g, pos);         /* first step before it, which names it now; the next step */
        return 1;                                   /* carries the rest) */
    }
    if (prev && !t->rh_ties && at != L && !t->step[L].rat && rec_step_has(&t->step[P], x) &&
        rec_step_has(&t->step[L], x) && (t->step[L].flags & SF_CARRY) && t->step[L].n > 1u &&
        rec_note_end(t, P, x, g, 1) >= 0) {
        step_del(&t->step[L], x);                   /* (carried into the step playing, up in the one before: it */
        rec_chord_end(t, x, at, P, g, pos);         /* ends there, at its own time) */
        return 1;
    }
    if (prev)
        g = 1, pos = abs * 128u + 1u;               /* (else: just after the step's start) */
    tie = t->step[L].time == ST_TIE;
    if (rec_note_end(t, L, x, g, 1) < 0)
        return 0;
    if (tie)
        rec_restart(t, L, abs, 1);                  /* (its TIE is a carry step now: the hold goes on from it) */
    t->rh_drop = 1;                                 /* the next step carries the rest */
    rec_chord_end(t, x, at, L, g, pos);
    return 1;
}
#endif
/* a key of a recorded note is up: the hold ends with the last one */
static void rec_release(track_t *t, uint32_t note)
{
    uint32_t i, k = 0, into, slen, half, lat, abs, at = 0;
    for (i = 0; i < t->rh_n; i++)
        if (t->rh_note[i] != note) {
            t->rh_at[k] = t->rh_at[i];
            t->rh_note[k++] = t->rh_note[i];
        } else {
            at = t->rh_at[i];
        }
    if (k == t->rh_n)
        return;                                     /* not one of them */
    if ((t->rh_n = (uint8_t)k)) {
#if FELUCCA_PLOCK && FELUCCA_AUTO
        if (rec_own_end(t, note, at))               /* others still held: its own end (REC QUANTIZE OFF) */
            return;
#endif
        rec_drop(t, note, at);                      /* (or at a step) */
        return;
    }
    abs = trk_grid(t, &into, &slen);
    half = slen / 2u;
    lat = REC_LAT * (uint32_t)song.g[G_BPM];
    lat = lat < half ? lat : half;
#if FELUCCA_PLOCK
    if (rec_exact())                                /* OFF: a TIE kept from a quarter in, the nearer length (rec_gate: */
        half /= 2u;                                 /* a NOTE, nudged or not, ends by its step's end, a TIE from 0.5) */
#endif
    if (t->rh_ties && abs == t->rh_last_abs && into <= half + lat && t->step[t->rh_last].time == ST_TIE) {
        t->step[t->rh_last] = t->rh_bak;            /* released early in it: not held into this step */
        t->rh_ties--;
    } else if (!t->rh_ties && abs == t->rh_start_abs && at != t->rh_start && into <= half + lat &&
               (t->step[t->rh_start].flags & SF_CARRY)) {
        step_t *s = &t->step[t->rh_start];          /* carried into this step (POLY), up early in it: not held */
        step_del(s, note);                          /* into it either: it ends at its start */
        if (!s->n) {
            s->time = ST_REST;
            s->flags = 0;
        }
#if FELUCCA_PLOCK
        {
            uint32_t p = trk_idx(t, abs - 1u);
            if (rec_exact() && t->step[p].time == ST_TIE)
                rec_gate(t, p, (int32_t)slen, slen, 1);   /* (the TIE before: its whole step) */
        }
#endif
        return;
    }
#if FELUCCA_PLOCK
    {
        int32_t d = (int32_t)(abs - (t->rh_start_abs + t->rh_ties));   /* steps from its last (-1: recorded ahead) */
        d = clamp(d, -1, 2);
        rec_len_end(t, d * (int32_t)slen + (int32_t)into - (int32_t)lat, slen, 0);
    }
#endif
#if FELUCCA_PLOCK && FELUCCA_AUTO
    if (t->rt_m && rec_poly(t) && rec_exact()) {    /* (its chord's keys up just before: they end with it, at the */
        uint32_t g, pos, prev;                      /* hold's last step's end) */
        (void)rec_up_at(t, &g, &pos, &prev);
        rec_chord_end(t, note, at, trk_idx(t, t->rh_start_abs + t->rh_ties), 0u, pos);
    }
    t->rt_m = 0;
#endif
}

/* LIVE recording, no click needed (REC: ui_input.c rec_toggle).
 *  playing: REC records the selected track at once (song.rec), quantised, overdub.
 *  stopped: REC arms (rec_wait). The first note played on the selected track:
 *   - a project with notes: starts the transport, that note is step 1, recording on.
 *     PLAY while armed starts the transport and the recording together.
 *   - an empty project: a FREE TAKE (ft_on). Play freely, as long as you like: no tempo, no
 *     grid. REC on the next downbeat closes the loop: its length sets the tempo (1, 2 or 4
 *     bars, the nearest the current tempo; within 3 % of it the tempo is kept), the notes are
 *     quantised to 1/16 into it with their lengths, and the loop plays on. PLAY drops the take. */
static volatile uint8_t rec_wait;             /* 1: armed, waits for a note */
#if FELUCCA_REC_MODES
/* The REC screen sets how (FELUCCA_REC_MODES, from SLOOP 2.3 by isod89, GPL-3.0; settings of the FM-1: the
 * settings record, project.c persist_t.bp23):
 *   KNOB 1 MODE (an empty project): FREE (the free take above) or TEMPO (record at the tempo set, as in a
 *          project with notes);
 *   KNOB 2 the length of the selected track: 1, 2 or 4 bars;
 *   KNOB 3 START (TEMPO, or a project with notes): NOTE (the first note starts the loop, as above) or COUNT
 *          (PLAY clicks one bar, 4 beats, then the loop and the recording start; notes played meanwhile only
 *          sound). The count-in runs on the internal clock only (with an external clock, PLAY follows it). */
static uint8_t rec_tempo;                     /* REC screen MODE: 0 FREE, 1 TEMPO (an empty project) */
static uint8_t rec_count;                     /* REC screen START: 0 NOTE, 1 COUNT (one bar of clicks) */
static volatile uint8_t ci_on;                /* the count-in runs (armed, COUNT, PLAY) */
static volatile uint8_t ci_beat;              /* its beats clicked so far - 1 (the UI shows 4 - ci_beat) */
static uint32_t ci_u;                         /* clock units since it started */
#endif
static volatile uint8_t rec_go;               /* recording just started (the UI says so) */
static void seq_start(void);
static void rec_begin(void)
{
    song.rec = (uint8_t)(1u << (song.sel % NTRK));
    rec_wait = 0;
    rec_go = 1;
}

#define FT_MAX 192u
#define FT_BLOCKS (24u * FS / CTL)            /* 24 s: 4 bars at 40 BPM, the longest loop */
#define FT_OPEN 0xFFFFu                       /* the key is still down */
typedef struct { uint16_t t, d; uint8_t note, vel; } ft_ev_t;   /* in blocks from the first note; drums: lane, level */
static ft_ev_t ft_ev[FT_MAX];
static uint32_t ft_n;
static volatile uint8_t ft_on;                /* a free take runs */
static uint8_t ft_trk;
static volatile uint32_t ft_t;                /* blocks since its first note */
static volatile uint32_t ft_btn_mask;         /* the REC button (the UI sets it): closes the take */
static volatile uint32_t ft_drop_mask;        /* the PLAY button: drops it */
static uint32_t ft_btn_prev;
static volatile uint8_t ft_bars;              /* the loop just closed: bars (the UI says so), 0xFF dropped */
static volatile uint32_t ft_close_ms;         /* when (the UI drops the press that closed it) */
static volatile uint8_t ft_closed;            /* (ft_close_ms is set) */

static int track_empty(const track_t *t)
{
    uint32_t k;
    for (k = 0; k < NSTEP; k++)
        if (is_drum(t) ? dstep_mask(&t->dstep[k]) != 0u : t->step[k].time == ST_NOTE && t->step[k].n)
            return 0;                             /* (the drum track's ACCENT lane sounds nothing: not counted; a default
                                                   * project has it four on the floor, model.c drum_defaults_steps) */
    return 1;
}
static int project_empty(void)
{
    uint32_t i;
    for (i = 0; i < NTRK; i++)
        if (!track_empty(&trk[i]))
            return 0;
    return 1;
}
static void steps_clear(track_t *t)           /* an empty pattern (synth: REST steps, drums: no lane) */
{
    uint32_t k;
    memset(t->step, 0, sizeof t->step);
    if (!is_drum(t))
        for (k = 0; k < NSTEP; k++)
            t->step[k].time = ST_REST;
#if FELUCCA_PLOCK
    locks_restore(t);                         /* (the parameters back to their base first) */
#endif
#if FELUCCA_AUTO
    auto_only_clear(t);                       /* (no nudge, lock, condition or chance either: auto.c) */
#endif
}

/* tempo x 10 of a loop of T blocks holding n bars of 4/4 */
static uint32_t ft_bpm10(uint32_t T, uint32_t n)
{
    uint32_t den = T * CTL;                       /* (n * 2400 * FS < 2^32 up to n = 4) */
    return den ? (n * 2400u * FS + den / 2u) / den : 0u;
}

/* the bars a loop of T blocks holds (1, 2 or 4: the tempo the nearest the current one, in
 * 40..240), 0 none; *bpm its tempo */
static uint32_t ft_fit(uint32_t T, uint32_t *bpm)
{
    static const uint8_t BARS[3] = {1, 2, 4};
    uint32_t i, best = 0, cur = (uint32_t)song.g[G_BPM] * 10u, err = 0xFFFFFFFFu;
    for (i = 0; i < 3u; i++) {
        uint32_t b = ft_bpm10(T, BARS[i]), e;
        if (b < 400u || b > 2400u)
            continue;
        e = b > cur ? b * 1000u / cur : cur * 1000u / b;   /* the ratio, x 1000 */
        if (e < err) {
            err = e;
            best = BARS[i];
            *bpm = (b + 5u) / 10u;
            if (e <= 1030u)
                *bpm = cur / 10u;                           /* played to the tempo set: keep it */
        }
    }
    return best;
}

static void ft_start(track_t *t)
{
    ft_on = 1;
    ft_trk = (uint8_t)trk_index(t);
    ft_t = 0;
    ft_n = 0;
    rec_wait = 0;
}

static void ft_note_on(uint32_t note, uint32_t vel)
{
    if (ft_n < FT_MAX && ft_t < FT_BLOCKS) {
        ft_ev[ft_n].t = (uint16_t)ft_t;
        ft_ev[ft_n].d = FT_OPEN;
        ft_ev[ft_n].note = (uint8_t)note;
        ft_ev[ft_n].vel = (uint8_t)vel;
        ft_n++;
    }
}

static void ft_note_off(uint32_t note)
{
    uint32_t i = ft_n;
    while (i--)
        if (ft_ev[i].note == note && ft_ev[i].d == FT_OPEN) {
            ft_ev[i].d = (uint16_t)(ft_t - ft_ev[i].t);
            return;
        }
}

#if FELUCCA_PLOCK && FELUCCA_MICRO
/* REC QUANTIZE OFF: free-take note i's start, quantised into step idx of a loop of len steps in T blocks, kept as the
 * step's nudge (1/64 of a step; the last note into a step sets it); -> the nudge */
static int32_t ft_nudge(track_t *t, uint32_t i, uint32_t idx, uint32_t T, uint32_t len)
{
    int32_t at = (int32_t)((ft_ev[i].t * len * 128u + T) / (2u * T));   /* where it was played, 1/64 steps */
    int32_t on = (int32_t)((ft_ev[i].t * len * 2u + T) / (2u * T) * 64u);   /* its step (unwrapped) */
    (void)step_micro_set(t, idx, clamp(at - on, MICRO_MIN, MICRO_MAX));
    return step_micro(t, idx);
}
#else
#define ft_nudge(t, i, idx, T, len) 0
#endif
/* the free take into a POLY part, its notes in their steps (ft_close: free-take note i now in step ft_ev[i].t, d its
 * steps, vel its GATE lock): their lengths over each other (as live, rec_note). Note i sounds in step s, from (0)
 * its own step or (1) a later one */
static int ft_snd(uint32_t i, uint32_t s, uint32_t len, uint32_t from)
{
    uint32_t off = (s + len - ft_ev[i].t) % len;
    return off >= from && off < (ft_ev[i].d ? ft_ev[i].d : 1u);
}
/* the notes sounding in step s (from: ft_snd) -> c, once each, up to 4 (c 0: counted only) -> how many */
static uint32_t ft_sounding(uint32_t s, uint32_t len, uint32_t from, uint8_t *c)
{
    uint8_t m[4];
    uint32_t i, k, n = 0;
    if (!c)
        c = m;
    for (i = 0; i < ft_n; i++)
        if (ft_snd(i, s, len, from)) {
            for (k = 0; k < n && c[k] != ft_ev[i].note; k++)
                ;
            if (k == n && n < 4u)
                c[n++] = ft_ev[i].note;
        }
    return n;
}
#if FELUCCA_PLOCK && FELUCCA_AUTO
/* REC QUANTIZE OFF (ft_close: d its steps, vel its end into its last one, 1/128): a chord's keys (the notes starting in
 * one step) up within 1/8 of a step before its last key end with it (D3, as live: rec_chord_end) */
static void ft_chords(void)
{
    uint32_t i, j;
    for (i = 0; i < ft_n; i++) {
        uint32_t e = (ft_ev[i].d - 1u) * 128u + ft_ev[i].vel, m = i, em = e;
        if (!ft_ev[i].vel || !ft_ev[i].d)
            continue;
        for (j = 0; j < ft_n; j++)
            if (j != i && ft_ev[j].vel && ft_ev[j].d && ft_ev[j].t == ft_ev[i].t &&
                (ft_ev[j].d - 1u) * 128u + ft_ev[j].vel > em)
                m = j, em = (ft_ev[j].d - 1u) * 128u + ft_ev[j].vel;
        if (m != i && em - e <= REC_CHORD_NEAR) {
            ft_ev[i].d = ft_ev[m].d;
            ft_ev[i].vel = ft_ev[m].vel;
        }
    }
}
/* free-take note i ends in step e at its own time (others go on over it): its end there, as live (rec_note_end); a TIE
 * there becomes a carry step of the notes sounding */
static void ft_own_end(track_t *t, uint32_t i, uint32_t e, uint32_t len)
{
    step_t *s = &t->step[e % NSTEP];
    uint32_t k;
    if (AL(t)->n + ngate_count(t->step) >= AUTO_MAX)
        return;
    if (s->time == ST_TIE) {
        uint8_t c[4];
        uint32_t n = ft_sounding(e, len, 0, c);
        memset(s, 0, sizeof *s);
        s->time = ST_NOTE;
        s->flags = SF_CARRY;                        /* (every note sounding: plays as the TIE) */
        s->n = (uint8_t)n;
        memcpy(s->note, c, n);
    }
    if (s->time != ST_NOTE || s->rat)
        return;
    for (k = 0; k < s->n && s->note[k] != ft_ev[i].note; k++)
        ;
    if (k < s->n)
        s->ngate[k] = (uint8_t)clamp(ft_ev[i].vel, 1, 127);
}
#endif
/* each step: notes start there: those going on join them (SF_CARRY); none: a TIE when all the notes of the step
 * before go on, else a carry step of those that do. A note's GATE lock on its last step when none goes on over it */
static void ft_poly(track_t *t, uint32_t len)
{
    uint32_t s, i, k, n;
    uint8_t c[4];
#if FELUCCA_PLOCK && FELUCCA_AUTO
    ft_chords();                                    /* (a chord's keys up together: one end) */
#endif
    for (s = 0; s < len; s++) {
        step_t *st = &t->step[s];
        if (!(n = ft_sounding(s, len, 1, c)))
            continue;
        if (st->time == ST_NOTE && st->n) {
            uint32_t m = st->n;
            for (i = 0; i < n; i++) {
                for (k = 0; k < m && st->note[k] != c[i]; k++)
                    ;
                if (k == m && st->n < 4u) {
                    st->note[st->n++] = c[i];
                    st->flags |= SF_CARRY;          /* (no room: the others end here) */
                }
            }
        } else if (n == ft_sounding((s + len - 1u) % len, len, 0, 0)) {
            memset(st, 0, sizeof *st);
            st->time = ST_TIE;
        } else {
            memset(st, 0, sizeof *st);
            st->time = ST_NOTE;
            st->flags = SF_CARRY;
            st->n = (uint8_t)n;
            memcpy(st->note, c, n);
        }
    }
#if FELUCCA_PLOCK
    for (i = 0; i < ft_n; i++)
        if (ft_ev[i].vel) {
            uint32_t e = (ft_ev[i].t + (ft_ev[i].d ? ft_ev[i].d : 1u) - 1u) % len;
            int32_t v = ft_ev[i].vel;                   /* (its last step a TIE: 0.5 + GATE; a NOTE: GATE) */
            if (!ft_sounding((e + 1u) % len, len, 1, 0))  /* (one going on over its end: it ends there) */
                rec_gate_set(t, e, t->step[e].time == ST_TIE ? clamp(v - 64, 1, 64) : v, 1u);
#if FELUCCA_AUTO
            else if (v < 128)                           /* (others go on: its own end, the next step a carry */
                ft_own_end(t, i, e, len);               /* of the rest, without it) */
#endif
        }
#endif
}
/* REC on the downbeat: the loop is the time from the first note to now */
static void ft_close(void)
{
    track_t *t = &trk[ft_trk % NTRK];
    uint32_t T = ft_t, bars, bpm = 0, len, i, k;
#if FELUCCA_PLOCK
    uint32_t ex;                                      /* REC QUANTIZE OFF: the starts and lengths as played */
#endif
    ft_on = 0;
    ft_close_ms = fm1_ms;
    ft_closed = 1;
    bars = ft_n && T >= FS / CTL / 2u ? ft_fit(T, &bpm) : 0u;
    if (!bars) {
        ft_bars = 0xFF;                               /* nothing played, or no tempo fits */
        return;
    }
    len = 16u * bars;
    undo_mark(t, (undo_sess += 4u) | 3u);             /* (undo: back to the empty project) */
    steps_clear(t);                                   /* (no tie left over from an old pattern) */
    for (i = 0; i < NTRK; i++) {                      /* the project is empty: one loop length */
        trk[i].p[P_SLEN] = (int16_t)len;
        trk[i].p[P_SDIV] = DUR_DEF_16;                /* 1/16 */
    }
    for (i = 0; i < ft_n; i++) {                      /* the notes, to the nearest step */
        uint32_t idx = (ft_ev[i].t * len * 2u + T) / (2u * T) % len;
        if (is_drum(t))
            dstep_set(&t->dstep[idx], ft_ev[i].note % DRUM_LANES, ft_ev[i].vel & 3u, 0);
        else
            step_add(t, idx, ft_ev[i].note, ft_ev[i].vel, vel_lvl(ft_ev[i].vel), 0);
    }
#if FELUCCA_PLOCK
    ex = rec_exact();
#endif
    if (!is_drum(t))
        for (i = 0; i < ft_n; i++) {                  /* their lengths: TIE steps, up to the next note */
            uint32_t d = ft_ev[i].d == FT_OPEN || ft_ev[i].t + ft_ev[i].d > T ? T - ft_ev[i].t : ft_ev[i].d;
            uint32_t idx = (ft_ev[i].t * len * 2u + T) / (2u * T) % len;
            uint32_t steps = (d * len * 2u + T) / (2u * T);
#if FELUCCA_PLOCK
            int32_t x = 0, xe = 0;                     /* (REC QUANTIZE OFF) its length, its end from its step: 1/128 */
            if (ex) {                                  /* (a NOTE ends by its step's end, k TIEs k + 0.5 .. k + 1) */
                x = (int32_t)(d * len * 128u / T);     /* (d < 2^16, len <= 64) */
                xe = x + 2 * ft_nudge(t, i, idx, T, len);
                xe = xe > 0 ? xe : 0;
                steps = xe < 128 ? 1u : (uint32_t)xe / 128u + ((uint32_t)xe % 128u >= 32u);
            }
#endif
            if (rec_poly(t)) {                         /* POLY: each its own length, over the others (ft_poly) */
                ft_ev[i].t = (uint16_t)idx;
                ft_ev[i].d = (uint16_t)(steps < len ? steps : len);
                ft_ev[i].vel = 0;                      /* (its length into its last step, 1/128; 0: none) */
#if FELUCCA_PLOCK
                if (ex && steps >= 1u && steps <= len)
                    ft_ev[i].vel = (uint8_t)clamp(steps > 1u ? xe - (int32_t)(steps - 1u) * 128 : x, 1, 255);
#endif
                continue;
            }
            for (k = 1; k < steps && k < len; k++) {
                step_t *s = &t->step[(idx + k) % len];
                if (s->time == ST_NOTE && s->n)
                    break;
                memset(s, 0, sizeof *s);
                s->time = ST_TIE;
            }
#if FELUCCA_PLOCK
            if (ex && k < steps && k < len)           /* cut by the next note: joins it */
                rec_gate_set(t, (idx + k - 1u) % len, REC_LEGATO_JOIN ? 127 : 0, REC_LEGATO_JOIN);
            else if (ex && k == steps)                /* (as long as it was held; not past the loop) */
                rec_gate_set(t, (idx + k - 1u) % len,       /* (the project was empty: every step its own) */
                             k > 1u ? clamp(xe - (int32_t)(k - 1u) * 128 - 64, 1, 64) : x, 1u);
#endif
        }
    if (!is_drum(t) && rec_poly(t))
        ft_poly(t, len);
    t->seq_active = 1;
    song.g[G_BPM] = (int16_t)bpm;
    ft_bars = (uint8_t)bars;
#if FELUCCA_ARRANGER
    arrangement_enabled = 0;
#endif
    seq_start();                                      /* this is the downbeat: the loop plays */
}

/* the UI: a REC / PLAY press is this one's (it runs the take, or just closed it): not the UI's */
static int ft_owns_press(void)
{
    return ft_on || (ft_closed && (uint32_t)(fm1_ms - ft_close_ms) < 300u);
}

/* a free take, once per block: REC closes it, PLAY drops it (their press, timed here, not by the UI) */
static void ft_block(void)
{
    uint32_t b = fm1_in.buttons & (ft_btn_mask | ft_drop_mask), press = b & ~ft_btn_prev;
    ft_btn_prev = b;
    if (!ft_on)
        return;
    ft_t++;
    if (press & ft_drop_mask) {
        ft_on = 0;                                    /* PLAY: dropped, nothing changes */
        ft_bars = 0xFF;
        ft_close_ms = fm1_ms;
        ft_closed = 1;
    } else if ((press & ft_btn_mask) || ft_t >= FT_BLOCKS) {
        FAST_CALL(seqev, ft_close)();
    }
}

/* ------------------------------------------------------------ erase --- */
/* EDIT + key: that note / sound goes from the selected pattern. Playing: from the step playing and
 * every step the sequencer enters while the key is held (MPC style); stopped: from every step. */
static uint8_t er_trk;
static uint32_t er_lanes;                     /* drums: lanes held (bit DRUM_ACC: the ACCENT lane) */
static uint32_t er_notes[4];                  /* synth: notes held (bit per MIDI note) */
static volatile uint8_t er_flash;             /* something was erased (the UI flashes) */

static int er_has(uint32_t note) { return (er_notes[(note >> 5) & 3u] >> (note & 31u)) & 1u; }
static void erase_step(track_t *t, uint32_t idx)
{
    if (is_drum(t)) {
        dstep_t *s = &t->dstep[idx];
        uint32_t l, m = dstep_lanes(s) & er_lanes;
        for (l = 0; m; l++, m >>= 1)
            if (m & 1u) {
                dstep_clr(s, l);
                er_flash = 1;
            }
    } else {
        step_t *s = &t->step[idx];
        uint32_t i, k = 0, lv = 0, rt = 0;
        if (s->time != ST_NOTE)
            return;
        for (i = 0; i < s->n; i++)
            if (!er_has(s->note[i])) {
                lv |= ((s->lvl >> (2u * i)) & 3u) << (2u * k);
                rt |= ((s->rat >> (2u * i)) & 3u) << (2u * k);
                s->ngate[k] = s->ngate[i];
                s->note[k++] = s->note[i];
            }
        if (k == s->n)
            return;
        er_flash = 1;
        s->n = (uint8_t)k;
        s->lvl = (uint8_t)lv;
        s->rat = (uint8_t)rt;
        for (i = k; i < 4u; i++)
            s->ngate[i] = 0;
        if (!k) {
            s->time = ST_REST;
            s->flags = 0;
            s->vel = 0;
        }
    }
}
static void erase_now(track_t *t)             /* a key just went down */
{
    uint32_t i, len = trk_len(t);
    undo_mark(t, undo_erase_sess);
    if (song.playing && t->seq_abs != SEQ_NONE) {
        erase_step(t, t->seq_idx % len);
    } else {
        for (i = 0; i < len; i++)
            erase_step(t, i);
    }
}
static FASTI(seqev) int erasing(const track_t *t) { return trk_index(t) == er_trk && (er_lanes || er_notes[0] || er_notes[1] || er_notes[2] || er_notes[3]); }
/* the wipe (the user, 2026-10-21): SHIFT2 + REC held while playing, every note of the selected track the sequencer
 * enters is erased, as EDIT + every key at once would: the erase masks on, one undo level for the whole hold
 * (undo_erase_sess), the step playing now goes too. lanes: a drum track's lanes wiped (a picked lane's alone, the user
 * 2026-10-22; read as it starts). A key's erase held meanwhile is given back at the end. 1: on */
static uint8_t wipe_on, wipe_sel;
static uint32_t wipe_lanes, wipe_notes[4];                /* (the key erase's masks while it wipes) */
static int seq_wipe(int on, uint32_t lanes)
{
    track_t *t = &trk[song.sel % NTRK];
    if (wipe_on && (!on || wipe_sel != song.sel)) {         /* the end (or another track picked: this one's wipe ends, below a new one begins) */
        fm1_irq_off();
        er_lanes = wipe_lanes;
        memcpy(er_notes, wipe_notes, sizeof er_notes);
        fm1_irq_on();
        wipe_on = 0;
    }
    if (on && !wipe_on && song.playing) {
        undo_erase_sess = (undo_sess += 4u) | 2u;           /* one undo for the whole hold */
        fm1_irq_off();
        wipe_lanes = er_trk == song.sel ? er_lanes : 0u;
        if (er_trk == song.sel)
            memcpy(wipe_notes, er_notes, sizeof wipe_notes);
        else
            memset(wipe_notes, 0, sizeof wipe_notes);
        er_trk = (uint8_t)song.sel;
        er_lanes = lanes;
        memset(er_notes, 0xFF, sizeof er_notes);
        wipe_sel = (uint8_t)song.sel;
        wipe_on = 1;
        erase_now(t);
        fm1_irq_on();
    }
    return wipe_on;
}

/* The Launchpad's Delete (io/launchpad/lp_unit.c lu_erase): held, it wipes the track it was pressed on exactly as the panel's wipe does (the same masks, the same
 * tick check `erasing`, one undo level for the pass). The UI's wipe_frame joins the two requests, so each frame one seq_wipe call decides: the panel's wins, else this
 * one while the transport plays and the track is still the selected one. */
static uint8_t wipe_ext_on, wipe_ext_trk;
static uint32_t wipe_ext_lanes;
static void seq_wipe_ext(int on, uint32_t trk, uint32_t lanes)
{
    wipe_ext_on = (uint8_t)(on != 0);
    wipe_ext_trk = (uint8_t)trk;
    wipe_ext_lanes = lanes;
}
static int seq_wipe_ext_get(uint32_t *lanes)
{
    if (!wipe_ext_on || !song.playing || song.sel != wipe_ext_trk)
        return 0;
    *lanes = wipe_ext_lanes;
    return 1;
}

/* ------------------------------------------------------------- arp --- */
/* where each track's held[i] came from, so the arp maps it again as it plays (arp_next: TRN, ROOT, SCALE, QNT as they
 * are now; SLOOP 2.6 d30d655, after Felucca 1.5 #191). held_key: the key + 1 (bits 0..4) and the octave buttons then
 * + 3 (bits 5..7); 0: not a key of the track's scale (MIDI in, the GM KIT, SLICE): held[i] plays as it is. held_dt:
 * held[i] above the key's own note (a chord's other notes). in_key: the key (+ 1) whose notes go into input_on now
 * (key_down, chord_revoice), 0: none. held[] keeps the notes as they went down: the key-ups find them there */
static uint8_t held_key[NTRK][16];
static int8_t held_dt[NTRK][16];
static uint8_t in_key;
/* who holds each of the arp's notes (bit i: held[i]): a key (arp_add; HOLD latches it) and / or the track's own
 * sequencer (arp_seq_on: a step's note while it would sound, the arp playing it in real time as a key's). A note goes
 * when neither does. Bits past nheld mean nothing (each add sets its own) */
static uint16_t held_kb[NTRK], held_sq[NTRK];
static void arp_keep(track_t *t, uint32_t keep)    /* the held notes whose bit is in keep stay, in order */
{
    uint32_t i, k = 0, ti = trk_index(t) % NTRK, kb = 0, sq = 0;
    for (i = 0; i < t->nheld; i++)
        if ((keep >> i) & 1u) {
            held_key[ti][k] = held_key[ti][i];
            held_dt[ti][k] = held_dt[ti][i];
            kb |= ((held_kb[ti] >> i) & 1u) << k;
            sq |= ((held_sq[ti] >> i) & 1u) << k;
            t->held[k++] = t->held[i];
        }
    t->nheld = (uint8_t)k;
    held_kb[ti] = (uint16_t)kb;
    held_sq[ti] = (uint16_t)sq;
}
/* note into the held notes for a key (kb) or the sequencer (sq) -> its index, 16 none (a repeated note: its own,
 * the source added) */
static uint32_t arp_hold(track_t *t, uint32_t note, uint32_t sq)
{
    uint32_t i, ti = trk_index(t) % NTRK;
    for (i = 0; i < t->nheld && t->held[i] != note; i++)
        ;
    if (i == t->nheld) {
        if (i == 16u)
            return 16u;
        held_key[ti][i] = 0;
        held_dt[ti][i] = 0;
        held_kb[ti] &= (uint16_t)~(1u << i);
        held_sq[ti] &= (uint16_t)~(1u << i);
        t->held[t->nheld++] = (uint8_t)note;
        if (t->nheld == 1u) {
            t->arp_new = 1;                         /* the first note: now (or on the grid just ahead) */
            t->arp_idx = 0xFFFFFFFFu;
        }
    }
    if (sq)
        held_sq[ti] |= (uint16_t)(1u << i);
    else
        held_kb[ti] |= (uint16_t)(1u << i);
    return i;
}
static void arp_add(track_t *t, uint32_t note)
{
    uint32_t i, n, ti = trk_index(t) % NTRK;
    if (t->p[P_AHOLD] && t->arp_phys == 0u)
        arp_keep(t, held_sq[ti]);                   /* new chord replaces the latched one (the sequencer's stay) */
    t->arp_phys++;                                  /* every key-down: arp_remove counts every key-up */
    n = t->nheld;
    i = arp_hold(t, note, 0);
    if (i == n && i < 16u) {                        /* (a new note: where its key is; 16 held: arp_hold took none) */
        uint32_t k = (in_key - 1u) % 27u, hk;
        hk = in_key && kb_scaled(t) ? (in_key | (uint32_t)(kb_oct[k] + 3) << 5) : 0u;   /* (the key's octave: a
                                                    * CHORD+ note added after OCT moved, too) */
        held_key[ti][i] = (uint8_t)hk;
        held_dt[ti][i] = (int8_t)(hk ? (int32_t)note - kb_root[k] : 0);
    }
}

static void arp_remove(track_t *t, uint32_t note)
{
    uint32_t i, ti = trk_index(t) % NTRK;
    if (t->arp_phys)
        t->arp_phys--;
    if (t->p[P_AHOLD])
        return;
    for (i = 0; i < t->nheld; i++)
        if (t->held[i] == note)
            held_kb[ti] &= (uint16_t)~(1u << i);    /* (the sequencer may hold it still) */
    arp_keep(t, (uint32_t)held_kb[ti] | held_sq[ti]);
}
/* the sequencer's side: a step's note while it would sound -> held by the arp, which plays it; its end -> 1 when the
 * arp had it from the sequencer (dropped there), 0 when it did not (it sounds as it is: ARP turned on while it played) */
static void arp_seq_on(track_t *t, uint32_t note) { FAST_CALL(seqev, arp_hold)(t, note, 1); }
static uint32_t arp_seq_off(track_t *t, uint32_t note)
{
    uint32_t i, ti = trk_index(t) % NTRK;
    for (i = 0; i < t->nheld; i++)
        if (t->held[i] == note && ((held_sq[ti] >> i) & 1u)) {
            held_sq[ti] &= (uint16_t)~(1u << i);
            arp_keep(t, (uint32_t)held_kb[ti] | held_sq[ti]);
            return 1;
        }
    return 0;
}
static uint32_t seq_arp(const track_t *t) { return t->p[P_AMODE] && !is_drum(t); }   /* the track's steps through its arp */

/* the next note of the arp: the held notes (sorted or as played) over OCT octaves, by MODE */
static uint32_t arp_next(track_t *t)
{
    uint32_t cnt = 0, list[64], play[64], len = 0, i, j, o, ti = trk_index(t) % NTRK;
    for (i = 0; i < t->nheld; i++) {               /* the notes as they play now (#191), each once */
        uint32_t x = t->held[i], s = held_key[ti][i];
        if (s) {                                    /* a key: through the scale as it is now */
            x = kb_pitch(t, (s & 31u) - 1u, (int32_t)(s >> 5) - 3);
            if (x == KB_SILENT)
                continue;                           /* (silent now: a black key under WHITE) */
            x = (uint32_t)clamp((int32_t)x + held_dt[ti][i], 0, 127);
        }
        for (j = 0; j < cnt && list[j] != x; j++)
            ;
        if (j == cnt)
            list[cnt++] = x;
    }
    if (!cnt)
        return KB_SILENT;                           /* (every key silent now) */
    FAST_COPY(seqev, play, list, cnt * sizeof play[0]);       /* (as played: BASS's others) */
    if (!t->p[P_AORDER])
        for (i = 1; i < cnt; i++)
            for (j = i; j > 0 && list[j - 1] > list[j]; j--) {
                uint32_t x = list[j];
                list[j] = list[j - 1];
                list[j - 1] = x;
            }
    for (o = 0; o < (uint32_t)t->p[P_AOCT]; o++)
        for (i = 0; i < cnt && len < 64u; i++)
            list[len++] = (uint32_t)clamp((int32_t)list[i] + 12 * (int32_t)o, 0, 127);
    t->arp_idx++;
    if (t->p[P_AMODE] == 6) {                       /* BASS (the user, 2026-10-21): every first note the lowest, every second the others in turn, in the order
                                                     * played (OCT stacks the others' octaves; one note held: that note) */
        uint32_t low = play[0], oth[64], no = 0, q = t->arp_idx, x;
        for (i = 1; i < cnt; i++)
            low = play[i] < low ? play[i] : low;
        for (o = 0; o < (uint32_t)t->p[P_AOCT]; o++)
            for (i = 0; i < cnt && no < 64u; i++)
                if (play[i] != low)
                    oth[no++] = (uint32_t)clamp((int32_t)play[i] + 12 * (int32_t)o, 0, 127);
        x = (q & 1u) && no ? oth[(q >> 1) % no] : low;
        return x;
    }
    switch (t->p[P_AMODE]) {
    case 2:
        j = len - 1u - t->arp_idx % len;
        break;
    case 3: {
        uint32_t cyc = len > 1u ? 2u * len - 2u : 1u, k = t->arp_idx % cyc;
        j = k < len ? k : cyc - k;
        break;
    }
    case 4:
        j = rng() % len;
        break;
    default:
        j = t->arp_idx % len;
        break;
    }
    return list[j];
}

/* the arp, once per block: on the transport's grid of RATE (with its SWING) while playing, from the
 * first key while stopped. A new chord starts at once unless the grid is just ahead. While recording,
 * each note it plays is recorded (what you hear) */
static FASTI(seqev) void arp_prev_off(track_t *t)           /* the note GATE past 100 % kept sounding ends */
{
    if (t->arp_prev) {
        FAST_CALL(seqev, trk_note_off)(t, t->arp_prev);
        FAST_CALL(seqev, seq_out_off)(t, t->arp_prev);
    }
    t->arp_prev = 0;
}
static void arp_tick(track_t *t, uint32_t adv)
{
    uint32_t div = (uint32_t)t->p[P_ARATE] % DUR_N, u = div_units(div), into, slen, abs = 0, fire = 0;
    if (t->arp_prev) {
        if (t->arp_poff <= adv)
            arp_prev_off(t);
        else
            t->arp_poff -= adv;
    }
    if (t->arp_note) {
        if (t->arp_off <= adv) {
            FAST_CALL(seqev, trk_note_off)(t, t->arp_note);
            FAST_CALL(seqev, seq_out_off)(t, t->arp_note);
            t->arp_note = 0;
        } else {
            t->arp_off -= adv;
        }
    }
    if (!t->p[P_AMODE] || !t->nheld) {
        arp_prev_off(t);
        if (!t->nheld && t->arp_note) {
            FAST_CALL(seqev, trk_note_off)(t, t->arp_note);
            FAST_CALL(seqev, seq_out_off)(t, t->arp_note);
            t->arp_note = 0;
        }
        t->arp_new = 0;
        return;
    }
    if (song.playing) {
        abs = grid_at(div, swings(div) ? swing_units(t->p[P_ASWING], u) : 0u, &into, &slen);
        if (t->arp_new) {
            t->arp_new = 0;
            t->arp_abs = into * 4u >= slen * 3u ? abs : abs - 1u;   /* the last quarter: the grid plays it */
        } else if (div != t->arp_den) {
            t->arp_abs = abs;                       /* RATE changed: the next step of the new grid plays */
        }
        t->arp_den = (uint8_t)div;
        if (abs + 1u == t->arp_abs)
            abs = t->arp_abs;                       /* ARP SWG turned up inside an odd step: no replay */
        fire = abs != t->arp_abs;
        t->arp_abs = abs;
    } else {
        if (t->arp_new) {
            t->arp_new = 0;
            t->arp_pos = u;
        }
        slen = u;
        t->arp_pos += adv;
        if (t->arp_pos >= u) {
            t->arp_pos = t->arp_pos - u < u ? t->arp_pos - u : 0;
            fire = 1;
        }
    }
    if (!fire)
        return;
    arp_prev_off(t);
    if (t->arp_note && t->p[P_AGATE] > 64 && t->arp_off) {   /* GATE past 100 %: it goes on under the next note */
        t->arp_prev = t->arp_note;
        t->arp_poff = t->arp_off;
    } else if (t->arp_note) {
        FAST_CALL(seqev, trk_note_off)(t, t->arp_note);
        FAST_CALL(seqev, seq_out_off)(t, t->arp_note);
    }
    t->arp_note = 0;
    if ((uint32_t)(rng() & 127u) <= (uint32_t)t->p[P_APROB]) {
        uint32_t n = arp_next(t);
        if (n == KB_SILENT)
            return;
        if (t->arp_prev == n)                       /* (the same pitch again: it ends, so the new one sounds) */
            arp_prev_off(t);
        ev_at(song.playing ? into : 0u);
        t->arp_note = (uint8_t)n;
        t->arp_off = slen * (uint32_t)t->p[P_AGATE] / 64u;
        FAST_CALL(seqx, trk_note_on)(t, n, 100);
        FAST_CALL(seqx, seq_out_on)(t, n, 100);
    }                                               /* (the arped notes are not recorded: the keys are, input_on) */
}

/* ------------------------------------------------------- note input --- */
/* armed and stopped, a note on the selected track: an empty project starts a free take, else the
 * note is the downbeat (the transport starts, recording on) */
static void arm_start(track_t *t)
{
#if FELUCCA_REC_MODES
    if (!rec_wait || t != TSEL || song.playing || ci_on)
        return;
    if (project_empty() && !rec_tempo) {
        ft_start(t);                              /* the first take sets the loop and the tempo */
    } else if (rec_count) {
        return;                                   /* COUNT: PLAY counts in; a note only sounds */
    } else {
#else
    if (!rec_wait || t != TSEL || song.playing)
        return;
    if (project_empty()) {
        ft_start(t);                              /* the first take sets the loop and the tempo */
    } else {
#endif
#if FELUCCA_ARRANGER
        arrangement_enabled = 0;
#endif
        seq_start();                              /* the note is the downbeat */
        if (song.playing)
            rec_begin();
    }
}

/* the velocity of the panel's keys (SHIFT2 + SELECT, op_input.c kvel_turn; the user, issue #134: "set the velocity of the keyboard while
 * playing"): played and recorded as the keys' note velocity. 100 is what the keys always gave. Not saved: 100 at power on */
static uint8_t key_vel = 100;
static void drum_input(uint32_t lane, uint32_t lvl, uint32_t rat, int rec);
#if FELUCCA_CHORDPLUS
static const uint8_t *in_chord;                    /* input_on's note is note in_chord_i of in_chord (CHORD+: STRUM) */
static uint32_t in_chord_n, in_chord_i;
#endif
static void input_on(track_t *t, uint32_t note, uint32_t vel)
{
    if (is_drum(t)) {                             /* (a GM note on the drum track: its lane; none near it: the kit's sound,
                                                   * not recorded) */
        if (lane_of_note(note) < DRUM_LANES)
            drum_input(lane_of_note(note), vel_lvl(vel), 0, 1);
        else
            FAST_CALL(seq, trk_note_on)(t, note, vel);
        return;
    }
    last_note = (uint8_t)note;
    arm_start(t);
    if (ft_on && t == &trk[ft_trk % NTRK])
        ft_note_on(note, vel);
    if (((song.rec >> trk_index(t)) & 1u) && song.playing)
        rec_note(t, note, vel, 0, 1);              /* (what you play, arp on or off; the arp plays it back as it plays any step: the user, 2026-10-21) */
    if (t->p[P_AMODE]) {
        arp_add(t, note);
        return;
    }
#if FELUCCA_CHORDPLUS
    if (in_chord) {                               /* a chord from the keys: maybe strummed (voice.c) */
        FAST_CALL(seq, trk_note_chord)(t, in_chord, in_chord_n, in_chord_i, vel);
        return;
    }
#endif
    FAST_CALL(seq, trk_note_on)(t, note, vel);
}

static void input_off(track_t *t, uint32_t note)
{
    if (is_drum(t)) {
        if (ft_on && IS_DRUMK(ft_trk) && lane_of_note(note) < DRUM_LANES)
            ft_note_off(lane_of_note(note));
        return;
    }
    if (ft_on && t == &trk[ft_trk % NTRK])
        ft_note_off(note);
    rec_release(t, note);
    arp_remove(t, note);                            /* both: the note may have started in the */
    trk_note_off(t, note);                          /* other mode (ARP switched while held) */
}

/* a drum hit from a key, MIDI or a roll: lane, level; rat: its ratchet when recorded (rolls); rec: it
 * may be recorded (a roll records one hit a step) */
static void drum_input(uint32_t lane, uint32_t lvl, uint32_t rat, int rec)
{
    track_t *t = TDRUM;
    if (lane > DRUM_ACC)
        return;                                     /* (no lane) */
    pen_lane = (uint8_t)lane;
    arm_start(t);
    if (ft_on && IS_DRUMK(ft_trk) && lane != DRUM_ACC)
        ft_note_on(lane, lvl);
    if (rec && ((song.rec >> TRK_DRUM) & 1u) && song.playing)
        rec_hit(t, lane, lvl, rat);
    if (lane != DRUM_ACC)                           /* (the ACCENT lane: recorded, no sound of its own) */
        FAST_CALL(seq, trk_note_on)(t, DLANE_NOTE(lane), lvl_vel(lvl, 100));
}

/* -------------------------------------------------------------- roll --- */
/* ARP + key: note repeat. The key plays at G_ROLL (a DUR index: any note value of the tempo) on the transport's grid
 * (stopped: from the press) until it or ARP is up. Recorded, a roll faster than the track's steps
 * becomes ratchets (1/32 on 1/16 steps: x2, 32T: x3, 1/64: x4). */
#define NROLL 4u
static struct {
    uint8_t on, key, trk, note, lvl;    /* note: the synth note, or the lane */
    uint32_t last;                      /* playing: the roll step last played; stopped: units since */
    uint32_t off;                       /* synth: units to its note-off, 0 = not sounding */
    uint32_t rec_abs;                   /* the step its last recorded hit went into */
} roll[NROLL];
static uint32_t roll_div(void) { return (uint32_t)clamp(song.g[G_ROLL], 0, (int32_t)DUR_N - 1); }
/* the lanes / notes a roll plays live on track t: the pattern does not play them meanwhile (no flam
 * with what was recorded, nor with what this roll is recording) */
static FASTI(seqev) uint32_t roll_lanes(const track_t *t)
{
    uint32_t r, m = 0;
    for (r = 0; r < NROLL; r++)
        if (roll[r].on && roll[r].trk == trk_index(t))
            m |= roll[r].note == DRUM_ACC ? 0u : 1u << (roll[r].note & 15u);   /* (an ACCENT roll: the hits play on) */
    return m;
}
static FASTI(seqev) int roll_has(const track_t *t, uint32_t note)
{
    uint32_t r;
    for (r = 0; r < NROLL; r++)
        if (roll[r].on && roll[r].trk == trk_index(t) && roll[r].note == note)
            return 1;
    return 0;
}

static void roll_hit(uint32_t r)
{
    track_t *t = &trk[roll[r].trk % NTRK];
    uint32_t u = div_units(roll_div()), su = div_units((uint32_t)t->p[P_SDIV]);
    uint32_t hits = su / u, rat = hits > 4u ? 3u : hits > 1u ? hits - 1u : 0u;
    uint32_t armed = ((song.rec >> trk_index(t)) & 1u) && song.playing, later, abs = 0, rec = 0;
    if (armed) {                                     /* one recorded hit a step: the ratchet does the rest */
        abs = rec_target(t, &later);
        rec = abs != roll[r].rec_abs;
        roll[r].rec_abs = abs;
    }
    if (is_drum(t)) {
        drum_input(roll[r].note, roll[r].lvl, rat, rec || !armed);
        if (roll[r].note != DRUM_ACC)
            FAST_CALL(seq, seq_out_on)(t, LANE_NOTE_OF(roll[r].note), lvl_vel(roll[r].lvl, 100));
        return;
    }
    arm_start(t);
    if (roll[r].off)
        trk_note_off(t, roll[r].note);
    FAST_CALL(seq, trk_note_on)(t, roll[r].note, lvl_vel(roll[r].lvl, 100));
    FAST_CALL(seq, seq_out_on)(t, roll[r].note, lvl_vel(roll[r].lvl, 100));
    roll[r].off = u / 2u;
    if (rec)
        rec_note(t, roll[r].note, 100, rat, 0);
    if (ft_on && t == &trk[ft_trk % NTRK])
        ft_note_on(roll[r].note, 100), ft_note_off(roll[r].note);
}

static void roll_start(uint32_t k, track_t *t, uint32_t note, uint32_t lvl)
{
    uint32_t r, den = roll_div(), into, slen, abs;
    for (r = 0; r < NROLL && roll[r].on; r++)
        ;
    if (r == NROLL)
        return;
    roll[r].on = 1;
    roll[r].key = (uint8_t)k;
    roll[r].trk = (uint8_t)trk_index(t);
    roll[r].note = (uint8_t)note;
    roll[r].lvl = (uint8_t)lvl;
    roll[r].off = 0;
    roll[r].rec_abs = SEQ_NONE;
    if (song.playing) {
        abs = grid_at(den, 0, &into, &slen);
        roll[r].last = abs;
        if (into * 4u >= slen * 3u)
            return;                                  /* the grid is just ahead: it starts there */
    } else {
        roll[r].last = 0;
    }
    roll_hit(r);
}

static void roll_end(uint32_t r)
{
    if (roll[r].on && roll[r].off && !IS_DRUMK(roll[r].trk)) {
        trk_note_off(&trk[roll[r].trk % NTRK], roll[r].note);
        seq_out_off(&trk[roll[r].trk % NTRK], roll[r].note);
    }
    if (roll[r].on && IS_DRUMK(roll[r].trk))
        seq_out_off(&trk[TRK_DRUM], LANE_NOTE_OF(roll[r].note));
    roll[r].on = 0;
}

static void roll_block(uint32_t adv)
{
    uint32_t r, den = roll_div(), u = div_units(den), into, slen;
    for (r = 0; r < NROLL; r++) {
        if (!roll[r].on)
            continue;
        if (roll[r].off) {
            if (roll[r].off <= adv) {
                FAST_CALL(seqev, trk_note_off)(&trk[roll[r].trk % NTRK], roll[r].note);
                FAST_CALL(seqev, seq_out_off)(&trk[roll[r].trk % NTRK], roll[r].note);
                roll[r].off = 0;
            } else {
                roll[r].off -= adv;
            }
        }
        if (song.playing) {
            uint32_t abs = grid_at(den, 0, &into, &slen);
            if (abs != roll[r].last) {
                roll[r].last = abs;
                ev_at(into);
                FAST_CALL(seqev, roll_hit)(r);
            }
        } else {
            roll[r].last += adv;
            if (roll[r].last >= u) {
                roll[r].last = roll[r].last - u < u ? roll[r].last - u : 0;
                FAST_CALL(seqev, roll_hit)(r);
            }
        }
    }
}

/* ---------------------------------------------------------- keyboard --- */
/* the level of a key on the drum track: OCT- held ghost, OCT+ held hard (not while the TEMPO page is up: they nudge) */
static uint32_t key_lvl(void)
{
    uint32_t b = dyn_off ? 0u : fm1_in.buttons;
    return (b & dyn_bit[0]) ? LV_GHOST : (b & dyn_bit[1]) ? LV_HARD : LV_NORM;
}

#if FELUCCA_CHORDPLUS
/* CHORD+ latch (the user, 2026-10-22): a black modifier key tapped twice within CM_DTAP_MS stays on for its track, as
 * if held; tapped once more it is released when the key is let go (RAM only: not saved, a power cycle drops it) */
#define CM_DTAP_MS 400u
static uint8_t cm_lock[NTRK];                          /* the modifiers latched, per track */
static uint32_t cm_tap_ms;                             /* fm1_ms of the last modifier press, and its key + 1 */
static uint8_t cm_tap_key;
static uint32_t chord_locked(uint32_t sel) { return cm_lock[sel % NTRK]; }
static void chord_tap(uint32_t k, uint32_t sel)        /* a modifier key went down: a second tap latches it */
{
    kb_nt[k][0] = 0;                                    /* (1: its release unlatches it, key_up) */
    if (cm_lock[sel % NTRK] & FAST_CALL(seqev, chord_mod_of_key)(k)) {
        kb_nt[k][0] = 1;
        cm_tap_key = 0;
        return;
    }
    if (cm_tap_key == k + 1u && fm1_ms - cm_tap_ms < CM_DTAP_MS) {
        cm_lock[sel % NTRK] |= (uint8_t)FAST_CALL(seqev, chord_mod_of_key)(k);
        cm_tap_key = 0;                                 /* (a third tap starts a new pair) */
        return;
    }
    cm_tap_key = (uint8_t)(k + 1u);
    cm_tap_ms = fm1_ms;
}
/* CHORD+: the modifiers held (the black keys down in chord mode), and the ones latched on track sel */
static uint32_t chord_mods(uint32_t sel)
{
    uint32_t k, m = chord_locked(sel);
    for (k = 0; k < 27u; k++)
        if (kb_kind[k] == KS_MOD)
            m |= chord_mod_of_key(k);
    return m;
}
/* a modifier went down or up: every chord held on part sel changes under the finger (the notes it loses end,
 * the ones it gains start; the ones it keeps ring on) */
static void chord_revoice(uint32_t sel)
{
    uint32_t k, i, j, mods = chord_mods(sel), mc = trk_midi_ch(sel);
    track_t *t = &trk[sel % NTRK];
    for (k = 0; k < 27u; k++) {
        uint8_t nw[4];
        uint32_t nn;
        if (kb_kind[k] != KS_NOTE || kb_trk[k] != sel || !t->p[P_CHORD] || is_drum(t))
            continue;
        nn = chord_play_notes(t, kb_root[k], mods, nw);
        for (i = 0; i < kb_n[k]; i++) {             /* the notes it loses */
            for (j = 0; j < nn && nw[j] != kb_nt[k][i]; j++)
                ;
            if (j == nn) {
                input_off(t, kb_nt[k][i]);
                midi_key_out(mc, kb_nt[k][i], 0u);         /* (sl24-midi: nothing on a channel that is OFF) */
            }
        }
        for (j = 0; j < nn; j++) {                  /* the notes it gains */
            for (i = 0; i < kb_n[k] && kb_nt[k][i] != nw[j]; i++)
                ;
            if (i == kb_n[k]) {
                in_key = (uint8_t)(k + 1u);         /* (a chord's new note: of this key, #191) */
                input_on(t, nw[j], key_vel);
                in_key = 0;
                midi_key_out(mc, nw[j], key_vel);
            }
        }
        memcpy(kb_nt[k], nw, nn);
        kb_n[k] = (uint8_t)nn;
    }
}
#endif

/* the drum keys that only pick a lane (the UI sets it every frame: the drum track, the transport playing, the drum track not
 * recording, OCT+ not held; every page since 2026-10-22, STEP only before): they sound nothing then, so a pick never plays over
 * the pattern (the user, 2026-10-21); stopped or recording they sound as ever, SHIFT2 + the key sounds the lane (the UI's audition) */
static volatile uint8_t pick_quiet;
static void seq_pick_quiet(uint32_t on) { pick_quiet = (uint8_t)(on != 0u); }
/* STEP, the drum track, REC on (the UI sets it every frame, op_step.c step_drum_rec): the black keys play their lane and
 * record the hit as the pads of every other page do (the user, 2026-11-01: "on SEQ, drums if REC is on black keys also
 * record notes"); the white keys stay steps */
static volatile uint8_t step_rec_blk;
static void seq_step_rec_black(uint32_t on) { step_rec_blk = (uint8_t)(on != 0u); }
static void key_down(uint32_t k)
{
    uint32_t layer = layer_now(), sel = song.sel % NTRK, i, mc;
    track_t *t = &trk[sel];
    kb_kind[k] = KS_NONE;
    kb_trk[k] = (uint8_t)sel;
    kb_n[k] = 0;
    if (layer == LY_STEP && step_rec_blk && is_drum(t) && FAST_CALL(seqev, punch_key)(k) < 0)
        layer = LY_PLAY;                              /* (STEP, REC on: a black key plays its lane and records, as on the other pages) */
    switch (layer) {
    case LY_FX: {                                     /* FX held: the white keys pick a punch-in effect */
        int32_t fx = FAST_CALL(seqev, punch_key)(k);
        kb_kind[k] = KS_FX;
        if (fx >= 0 && fx < (int32_t)PUNCH_NFX) {
#if FELUCCA_PUNCH_LATCH
            punch.keybit = 0;                         /* latched: the key's release leaves it (punch.c) */
            punch.req = punch.req == (int8_t)fx ? (int8_t)-1 : (int8_t)fx;   /* its key again: off */
#else
            punch.req = (int8_t)fx;
            punch.keybit = 1u << k;
#endif
        }
        return;
    }
    case LY_STEP:
    case LY_SCALE:
    case LY_MIX:
#if FELUCCA_PATTERNS
    case LY_PAT:
#endif
    case LY_SONG:                                     /* the UI's: steps, the key, the mix, the sections */
        kb_kind[k] = KS_UI;
        kb_nt[k][0] = (uint8_t)layer;                 /* (its key-up goes to the same layer) */
        FAST_CALL(seqev, lk_push)(layer, k, 1);
        return;
    case LY_OPS:                                      /* ENV held on FM6: a black key picks what to edit (the UI's), */
        if (FAST_CALL(seqev, punch_key)(k) < 0) {                       /* the white keys play (audition while editing) */
            kb_kind[k] = KS_UI;
            kb_nt[k][0] = (uint8_t)layer;
            FAST_CALL(seqev, lk_push)(layer, k, 1);
            return;
        }
        break;
    case LY_ERASE:
#if DL_ANY
        if (is_drum(t) && dl_ui_pick) {               /* a SOUND page up: EDIT + a key picks that sound (ui_drums.c) */
            kb_kind[k] = KS_UI;
            kb_nt[k][0] = (uint8_t)layer;
            FAST_CALL(seqev, lk_push)(layer, k, 1);
            return;
        }
#endif
        kb_kind[k] = KS_ERASE;
        if (!erasing(t) || er_trk != sel)
            undo_erase_sess = (undo_sess += 4u) | 2u;  /* a new erase: one undo */
        if (er_trk != sel) {
            er_lanes = 0;
            er_notes[0] = er_notes[1] = er_notes[2] = er_notes[3] = 0;
            er_trk = (uint8_t)sel;
        }
        if (is_drum(t)) {
            if (FAST_CALL(seqev, kb_drum_lane)(k) == DLANE_NONE) {
                kb_kind[k] = KS_NONE;                 /* (a key with no lane erases nothing) */
                return;
            }
            kb_nt[k][0] = (uint8_t)FAST_CALL(seqev, kb_drum_lane)(k);
            kb_n[k] = 1;
            er_lanes |= 1u << kb_nt[k][0];
        } else {
            uint32_t n = FAST_CALL(seqev, kb_map)(t, k);
            if (n == KB_SILENT)
                return;
            kb_n[k] = (uint8_t)(t->p[P_CHORD] ? FAST_CALL(seqev, chord_notes)(t, n, kb_nt[k]) : 1u);
            if (!t->p[P_CHORD])
                kb_nt[k][0] = (uint8_t)n;
            for (i = 0; i < kb_n[k]; i++)
                er_notes[(kb_nt[k][i] >> 5) & 3u] |= 1u << (kb_nt[k][i] & 31u);
        }
        FAST_CALL(seqev, erase_now)(t);
        return;
    default:
        break;
    }
    if (is_drum(t)) {                                 /* the drum track: the key's lane */
        uint32_t lane = FAST_CALL(seqev, kb_drum_lane)(k), lvl = key_lvl();
        if (layer != LY_ROLL)
            lvl = LV_NORM;                            /* (the Optimist UI: OCT- / OCT+ held are SHIFT / SHIFT2, mute and select;
                                                       * a ghost or hard hit is entered on STEP; the ARP layer keeps its rolls') */
        if (FAST_CALL(seqev, punch_key)(k) >= 0 && layer == LY_PLAY) {  /* the Optimist UI: a white key is a step on every page (the user, */
            kb_kind[k] = KS_UI;                       /* 2026-10-16: "while in drum mode they are always the step seq"): */
            kb_nt[k][0] = (uint8_t)LY_STEP;           /* the UI's (op_step.c step_key), as STEP's */
            FAST_CALL(seqev, lk_push)(LY_STEP, k, 1);
            return;
        }
        if (lane == DLANE_NONE)
            return;                                   /* (a key with no lane plays nothing) */
        kb_nt[k][0] = (uint8_t)lane;
        kb_n[k] = 1;
        if (layer == LY_ROLL) {
            kb_kind[k] = KS_ROLL;
            FAST_CALL(seqev, roll_start)(k, t, lane, lvl);
            return;
        }
        if (pick_quiet && lane != DRUM_ACC && layer == LY_PLAY)
            return;                                   /* (a pick while playing: select only; kb_kind stays NONE) */
        kb_kind[k] = KS_DRUM;
        FAST_CALL(seqev, drum_input)(lane, lvl, 0, 1);
        mc = trk_midi_ch(sel);
        if (lane != DRUM_ACC)
            FAST_CALL(seqev, midi_key_out)(mc, LANE_NOTE_OF(lane), lvl_vel(lvl, 100));
        return;
    }
    {
        uint32_t n = FAST_CALL(seqev, kb_map)(t, k);
        if (n == KB_SILENT) {
#if FELUCCA_CHORDPLUS
            if (t->p[P_CHORD] && layer == LY_PLAY && FAST_CALL(seqev, chord_mod_of_key)(k)) {   /* CHORD+: a modifier key */
                kb_kind[k] = KS_MOD;
                chord_tap(k, sel);
                FAST_CALL(seqev, chord_revoice)(sel);
            }
#endif
            return;
        }
        if (layer == LY_ROLL) {
            kb_kind[k] = KS_ROLL;
            kb_nt[k][0] = (uint8_t)n;
            kb_n[k] = 1;
            FAST_CALL(seqev, roll_start)(k, t, n, LV_NORM);
            return;
        }
        kb_kind[k] = KS_NOTE;
        kb_root[k] = (uint8_t)n;
        kb_oct[k] = (int8_t)song.octave;
#if FELUCCA_CHORDPLUS
        if (t->p[P_CHORD]) {
            kb_n[k] = (uint8_t)FAST_CALL(seqev, chord_play_notes)(t, n, FAST_CALL(seqev, chord_mods)(sel), kb_nt[k]);   /* (the modifiers held or latched, voiced) */
#else
        if (t->p[P_CHORD]) {
            kb_n[k] = (uint8_t)FAST_CALL(seqev, chord_notes)(t, n, kb_nt[k]);
#endif
        } else {
            kb_nt[k][0] = (uint8_t)n;
            kb_n[k] = 1;
        }
        mc = trk_midi_ch(sel);
        in_key = (uint8_t)(k + 1u);                   /* (the arp keeps the key: arp_add, #191) */
        for (i = 0; i < kb_n[k]; i++) {
#if FELUCCA_CHORDPLUS
            in_chord = kb_n[k] > 1u ? kb_nt[k] : 0;   /* (STRUM: the sound; MIDI out gets the chord at once) */
            in_chord_n = kb_n[k];
            in_chord_i = i;
            FAST_CALL(seqev, input_on)(t, kb_nt[k][i], key_vel);
            in_chord = 0;
#else
            FAST_CALL(seqev, input_on)(t, kb_nt[k][i], key_vel);
#endif
            FAST_CALL(seqev, midi_key_out)(mc, kb_nt[k][i], key_vel);
        }
        in_key = 0;
        kb_shown = kb_nt[k][0];
        for (i = 1; i < kb_n[k]; i++)
            kb_shown = kb_nt[k][i] < kb_shown ? kb_nt[k][i] : kb_shown;   /* (a chord: its lowest) */
        kb_shown_n++;
        /* the pen of the SEQ layer: the keys down now (a chord), else this note */
        if (!(kb_prev & ~(1u << k)) || pen_n >= 4u)
            pen_n = 0;
        for (i = 0; i < kb_n[k] && pen_n < 4u; i++)
            pen_note[pen_n++] = kb_nt[k][i];
        pen_oct = (int8_t)song.octave;
    }
}

static void key_up(uint32_t k)
{
    uint32_t i, mc, kind = kb_kind[k];
    track_t *t = &trk[kb_trk[k] % NTRK];
    kb_kind[k] = KS_NONE;
    switch (kind) {
    case KS_FX:
        if (punch.keybit == 1u << k) {                /* its key is up: the mix comes back */
            punch.keybit = 0;
            punch.req = -1;
        }
        return;
    case KS_UI:
        FAST_CALL(seqev, lk_push)(kb_nt[k][0], k, 0);
        return;
#if FELUCCA_CHORDPLUS
    case KS_MOD:                                    /* a CHORD+ modifier let go: the chords held change back */
        if (kb_nt[k][0])                            /* (pressed while latched: released now) */
            cm_lock[kb_trk[k] % NTRK] &= (uint8_t)~FAST_CALL(seqev, chord_mod_of_key)(k);
        FAST_CALL(seqev, chord_revoice)(kb_trk[k]);
        return;
#endif
    case KS_ERASE:
        if (is_drum(t))
            er_lanes &= ~(1u << kb_nt[k][0]);
        else
            for (i = 0; i < kb_n[k]; i++)
                er_notes[(kb_nt[k][i] >> 5) & 3u] &= ~(1u << (kb_nt[k][i] & 31u));
        return;
    case KS_ROLL:
        for (i = 0; i < NROLL; i++)
            if (roll[i].on && roll[i].key == k)
                FAST_CALL(seqev, roll_end)(i);
        return;
    case KS_NOTE:
        mc = trk_midi_ch(kb_trk[k] % NTRK);
        for (i = 0; i < kb_n[k]; i++) {
            FAST_CALL(seqev, input_off)(t, kb_nt[k][i]);
            FAST_CALL(seqev, midi_key_out)(mc, kb_nt[k][i], 0u);
        }
        return;
    case KS_DRUM:
        if (kb_nt[k][0] == DRUM_ACC)
            return;                                 /* (the ACCENT lane: no note was sent) */
        if (ft_on && IS_DRUMK(ft_trk))
            FAST_CALL(seqev, ft_note_off)(kb_nt[k][0]);
        mc = trk_midi_ch(TRK_DRUM);
        FAST_CALL(seqev, midi_key_out)(mc, LANE_NOTE_OF(kb_nt[k][0]), 0u);
        return;
    default:
        return;
    }
}

/* the UI asks to hear drum sounds (a sound or a step picked with a knob, a step set from a key): aud_lanes the
 * lanes, each at its level aud_lvl (2 bits a lane), played here, in the audio context (SLOOP 2.4, isod89, GPL-3.0) */
static volatile uint32_t aud_lanes, aud_lvl;
static void audition_req(uint32_t lanes, uint32_t lvls)
{
    if (song.playing)                 /* a pick or a step set previews only while the transport is stopped */
        return;
    fm1_irq_off();
    aud_lvl = lvls;
    aud_lanes = lanes & DRUM_LMASK;
    fm1_irq_on();
}
static void audition_lane(uint32_t lane) { audition_req(lane < DRUM_LANES ? 1u << lane : 0u, 0u); }   /* (LV_NORM = 0) */
static void audition_step(const dstep_t *s)            /* every sound of a drum step, at its level */
{
    uint32_t m = dstep_mask(s), lv = 0, l;
    for (l = 0; l < DRUM_LANES; l++)
        if ((m >> l) & 1u)
            lv |= dstep_lvl(s, l) << (2u * l);
    audition_req(m, lv);
}
/* the UI asks to hear a synth track's notes (STEP ENTRY, op_stepentry.c: a key that adds a note, KNOB 1 landing on a step):
 * up to 4 notes, played here in the audio context for AUD_NOTE_BLOCKS (~200 ms, a keyboard's short note), then let go.
 * Stopped only, as the drums' audition. A new request ends the notes still sounding first */
#define AUD_NOTE_BLOCKS (FS / CTL / 5u)
static volatile uint8_t an_req, an_trk, an_n, an_nt[4], an_vel;
static uint8_t an_on_trk, an_on_n, an_on_nt[4];         /* (the audio context's: what sounds now) */
static uint32_t an_left;
static void audition_notes(uint32_t tr, const uint8_t *nt, uint32_t n, uint32_t vel)
{
    uint32_t i;
    if (tr >= NTRK || !n)
        return;                                         /* (playing too: STEP ENTRY while the sequencer runs, op_stepentry.c) */
    fm1_irq_off();
    for (i = 0; i < n && i < 4u; i++)
        an_nt[i] = nt[i];
    an_n = (uint8_t)(n < 4u ? n : 4u), an_trk = (uint8_t)tr, an_vel = (uint8_t)(vel ? vel : 1u);
    an_req = 1;
    fm1_irq_on();
}
static void audition_notes_block(void)
{
    uint32_t i;
    if (an_on_n && (an_req || !--an_left)) {            /* (their time over, or new ones asked) */
        for (i = 0; i < an_on_n; i++)
            FAST_CALL(seqev, trk_note_off)(&trk[an_on_trk % NTRK], an_on_nt[i]);
        an_on_n = 0;
    }
    if (!an_req)
        return;
    an_req = 0;
    an_on_trk = an_trk, an_on_n = an_n, an_left = AUD_NOTE_BLOCKS;
    for (i = 0; i < an_on_n; i++) {
        an_on_nt[i] = an_nt[i];
        FAST_CALL(seqx, trk_note_on)(&trk[an_on_trk % NTRK], an_on_nt[i], an_vel);
    }
}
/* key k's notes on synth track t as the keys play them (kb_map: QNT, ROOT, SCALE, TRN and the octave; chord mode: the key's
 * chord, chord_notes, without CHORD+'s modifiers and voicing); -> how many (0: a silent key). STEP ENTRY's (op_stepentry.c) */
static uint32_t kb_notes(const track_t *t, uint32_t k, uint8_t *nt)
{
    uint32_t n = kb_map(t, k);
    if (n == KB_SILENT || is_drum(t))
        return 0;
    if (t->p[P_CHORD])
        return chord_notes(t, n, nt);
    nt[0] = (uint8_t)n;
    return 1;
}
static void audition_block(void)
{
    uint32_t m = aud_lanes, lv = aud_lvl, l;
    audition_notes_block();
    if (!m)
        return;
    aud_lanes = 0;
    for (l = 0; m; l++, m >>= 1)
        if (m & 1u)
            FAST_CALL(seqx, trk_note_on)(TDRUM, DLANE_NOTE(l), lvl_vel((lv >> (2u * l)) & 3u, 100));
}

static void keyboard_block(void)
{
    uint32_t cur = fm1_in.notes, ch = cur ^ kb_prev, k, r;
    audition_block();
    if (!(layer_buttons() & ly_bit[LY_ROLL]))         /* ARP up (and not locked): the rolls end (the keys stay silent) */
        for (r = 0; r < NROLL; r++)
            if (roll[r].on)
                FAST_CALL(seqev, roll_end)(r);
    if (!ch)
        return;
    if (kb_boot_hold) {                                 /* #137: under the splash (their release: KS_NONE, silent too) */
        kb_prev = cur;
        return;
    }
    for (k = 0; k < 27u; k++) {
        if (!((ch >> k) & 1u))
            continue;
        if ((cur >> k) & 1u)
            key_down(k);
        else
            key_up(k);
        kb_prev ^= 1u << k;                           /* (key_down sees the keys down before it) */
    }
}

/* LIVE: one record arm at most, on the selected track; selecting another track moves it there
 * (an arm follows too: it waits for a note on the track selected; a free take stays on its track) */
static void rec_follow(uint32_t sel)
{
    if (song.rec)
        song.rec = (uint8_t)(1u << (sel % NTRK));
}

/* -------------------------------------------------------- metronome --- */
/* A wood block on every beat, louder on the first of the bar, its own
 * fixed voice (fx.c click_note: the same with any kit; not recorded, not muted with the drum track).
 * GLO > GLOBAL CLICK: OFF (0, default: LIVE needs none), REC = while a track records,
 * ON = while playing, AUTO = only in record mode (armed or recording; the count-in clicks are its own; the user,
 * 2026-10-31: "auto click should only trigger when record mode is on. and the volume is way too loud"). Level: 12 dB
 * under the old 120 / 72 velocities (the user, same day). */
#define CLICK_REC 1
#define CLICK_ON 2
#define CLICK_AUTO 3
#define CLICK_VEL_BAR 30u                       /* the bar's first beat (was 120) */
#define CLICK_VEL_BEAT 18u                      /* the other beats (was 72): both 12 dB down */
static uint32_t click_last = SEQ_NONE;          /* the beat it last played */
static void click_tick(void)
{
    uint32_t mode = (uint32_t)song.g[G_CLOCK];
    if (!song.playing)
        return;
    if (clk_beat == click_last)
        return;
    click_last = clk_beat;
    ev_at(clk_pos);
    if (mode == CLICK_ON || (mode == CLICK_REC && song.rec) || (mode == CLICK_AUTO && (song.rec || rec_wait)))
        click_note(clk_beat % 4u ? 76u : 77u, clk_beat % 4u ? CLICK_VEL_BEAT : CLICK_VEL_BAR);
}

/* -------------------------------------------------------- sequencer --- */
#if FELUCCA_ARRANGER
/* ---- LIVE SECTIONS (SAVE held + key, ui_layers.c): a section asked for while playing starts on the
 * next bar, every track from its step 0 (as the song does). SONG REC writes the order you play into the
 * song chain (arrangement): each section with the bars it played, from the bar after the arm. */
static volatile int8_t live_req = -1;              /* section asked for (UI), applied on the next bar */
static volatile uint8_t live_now;                  /* ... applied at the next block instead (the UI's SHIFT2 + a scene key: as soon as possible) */
static volatile int8_t live_sec = -1;              /* the section playing: last jumped to, loaded or stored */
static uint32_t live_bar = 0xFFFFFFFFu;            /* clk_beat / 4 of the last bar seen */
static uint32_t live_nbar;                         /* the bars completed since the scene was applied (counted at each bar line) */
static volatile uint8_t live_len;                  /* the bars of the scene playing (the UI sets it at a launch): a launch waits for the end of a pass of them; 0 / 1: the next bar */
#if FELUCCA_QCHAIN
/* QUICK CHAIN (SLOOP 2.4, isod89/sloop-fm1 8d3823f seq.c chain_*, GPL-3.0-only): SAVE held, two or more section
 * taps: the sections in order, looped, each for the bars its longest pattern takes (chain_bar, worked out by the UI
 * as it is made); RAM only, STOP or another jump ends it. The UI writes it whole with the IRQ off, chain_n last */
#define CHAIN_MAX 8u
static volatile uint8_t chain_sec[CHAIN_MAX], chain_bar[CHAIN_MAX];
static volatile uint8_t chain_n, chain_i;          /* entries (0: none); the one playing */
#endif
static volatile uint8_t srec;                      /* SONG REC: 0 off, 1 armed (from the next bar), 2 recording */
static arr_entry_t srec_e[ARR_STEPS];
static volatile uint8_t srec_n;                    /* entries so far (the last one still growing) */
static volatile uint8_t srec_done;                 /* the chain was written: n parts (0xFF: nothing played) */

static void srec_finish(void)                      /* (audio ISR, or the UI with the IRQ off) */
{
    uint32_t i, n = 0;
    for (i = 0; i < srec_n; i++)
        if (srec_e[i].bars)
            srec_e[n++] = srec_e[i];
    if (n) {
        arrangement.count = (uint8_t)n;
        arrangement.loop = 0;
        for (i = 0; i < n; i++)
            arrangement.entry[i] = srec_e[i];
    }
    srec_done = (uint8_t)(n ? n : 0xFFu);
    srec = 0;
    srec_n = 0;
}
static void srec_add(uint32_t s)
{
    if (srec_n >= ARR_STEPS) {
        srec_finish();                              /* the chain is full: what was played so far */
        return;
    }
    srec_e[srec_n].scene = (uint8_t)s;
    srec_e[srec_n].bars = 0;
    srec_n++;
}
/* STOP (or SONG REC pressed again): the bar playing counts if it had begun */
static void srec_stop(void)
{
    if (srec == 2u && srec_n && srec_e[srec_n - 1u].bars < 64u &&
        ((!(clk_beat & 3u) && (clk_beat >> 2) != live_bar) || (clk_beat & 3u)))
        srec_e[srec_n - 1u].bars++;
    if (srec == 2u)
        srec_finish();
    srec = 0;
}
static void seq_reset_tracks(uint32_t pos);
static FASTI(seqev) void seq_loops_drop(void);
static void live_block(void)                       /* once a block while playing a loop (not the song) */
{
    int asap = live_now && live_req >= 0;           /* (a scene asked for as soon as possible: no waiting for the bar) */
    if (!asap && ((clk_beat & 3u) || (clk_beat >> 2) == live_bar))
        return;
    if (!asap) {
        live_bar = clk_beat >> 2;                   /* a new bar */
        live_nbar++;
    }
    if (srec == 2u && srec_n) {
        arr_entry_t *e = &srec_e[srec_n - 1u];
        if (e->bars < 64u) {
            e->bars++;
        } else {                                    /* (64 bars of one section: it goes on in the next entry) */
            FAST_CALL(seqev, srec_add)(e->scene);
            if (srec == 2u)
                srec_e[srec_n - 1u].bars = 1;
        }
    }
#if FELUCCA_QCHAIN
    if (chain_n && live_req < 0 && live_bar >= chain_bar[chain_i % CHAIN_MAX]) {   /* this entry played its bars */
        chain_i = (uint8_t)((chain_i + 1u) % (chain_n < CHAIN_MAX ? chain_n : CHAIN_MAX));
        live_req = (int8_t)chain_sec[chain_i];
    }
#endif
    uint32_t ll = live_len;                         /* (one read: the UI may set it between two reads of the volatile) */
    if (live_req >= 0 && (asap || ll < 2u || live_nbar % ll == 0u)) {   /* (the scene playing has not played its bars: the launch waits) */
        uint32_t s = (uint32_t)live_req;
        live_req = -1;
        live_now = 0;
        live_nbar = 0;
        {                                           /* (the UI asked for a section it checked: no hash here) */
            FAST_CALL(seqev, arrangement_apply)(s);
            song.rec = 0;                           /* (a take does not run on into another section) */
            live_sec = (int8_t)s;
            FAST_CALL(seqev, seq_reset_tracks)(clk_pos);              /* on the bar: every track from its step 0 */
            seq_loops_drop();
            live_bar = 0;
            if (srec == 2u)
                FAST_CALL(seqev, srec_add)(s);
        }
    }
    if (srec == 1u && live_sec >= 0) {
        srec = 2;
        srec_n = 0;
        FAST_CALL(seqev, srec_add)((uint32_t)live_sec);
    }
}
#endif

/* every track from its step 0, together, at pos units into beat 0 (a song section: the arranger's
 * remainder, so the new section starts exactly on its bar) */
static FASTI(seqev) void seq_loops_drop(void)                 /* a song section brings its own patterns: every track plays whole */
{
    uint32_t i;
    for (i = 0; i < NTRK; i++)
        trk_loop_drop(&trk[i]);
}
static void seq_reset_tracks(uint32_t pos)
{
    uint32_t i;
    for (i = 0; i < NTRK; i++) {
        track_t *t = &trk[i];
        t->seq_abs = SEQ_NONE;
#if FELUCCA_PATTERNS
        t->org = 0;                                /* (every pattern from its step 1, together) */
#endif
#if FELUCCA_COND
        cond_reset(i);                             /* (the step conditions count from loop 1 again) */
#endif
        t->seq_idx = 0;
        t->rskip_n = 0;
        t->rskip_lanes = 0;
        t->rskip_abs = SEQ_NONE;
        t->rh_n = 0;
        t->arp_new = t->nheld != 0;
#if FELUCCA_PLOCK
        lk_n[i] = 0;                               /* (a section just loaded: its own values; nothing in force) */
#endif
    }
#if DLA_ON
    dla_locks_off();                               /* (the lanes' locks: none in force; their holds: motion_begin) */
#endif
    for (i = 0; i < NROLL; i++)
        roll[i].last = SEQ_NONE - 1u;               /* (a roll held over the start: on the grid from here) */
    clk_beat = 0;
    clk_pos = pos;
#if FELUCCA_ARRANGER
    live_bar = 0xFFFFFFFFu;                        /* (bar 0 is a new bar: SONG REC can start on it) */
    live_nbar = 0xFFFFFFFFu;                       /* (bar 0 is a new bar: no bar completed yet, 0 after its count) */
#endif
#if FELUCCA_FILLS
    fill_last_bar = 0xFFFFFFFFu;                   /* (the same for an armed fill bar: a section's bar 0) */
#endif
    click_last = SEQ_NONE;
    song.tick = 0;
#if FELUCCA_MOTION || FELUCCA_PLOCK
    motion_begin();                                /* (auto_base.c: every track from its patch) */
#endif
    song.playing = 1;
    slicer_start(pos);                             /* slicer.c: its step 0 with the sequencer's */
}


static void song_backup(void);                     /* project.c: song mode keeps the loop you made */
static void song_restore(void);

#if FELUCCA_MIDI_CLKOUT
static uint8_t clko_started;                       /* seq_start ran since the last block (io/midi/clock_out.c: FA) */
#endif
static void seq_start(void)
{
#if FELUCCA_ARRANGER
    if (arrangement_enabled && !song.playing) {
#if FELUCCA_QCHAIN
        chain_n = 0;                               /* (the song, not a quick chain) */
#endif
        rec_wait = 0;                              /* song mode plays, it does not record */
        song_backup();
    }
    if (!arrangement_start()) return;
#endif
    seq_reset_tracks(0);
#if FELUCCA_MIDI_CLKOUT
    clko_started = 1;                              /* (a restart while playing: FA again) */
#endif
}

/* a seq note's end: out of the arp when it held it (seq_arp), else its voice and its MIDI note off */
static void seq_note_end(track_t *t, uint32_t note)
{
    if (arp_seq_off(t, note))
        return;
    trk_note_off(t, note);
    seq_out_off(t, note);
}
static FASTI(seqev) void seq_release(track_t *t)
{
    uint32_t i;
    for (i = 0; i < t->seq_n; i++)
        FAST_CALL(seqev, seq_note_end)(t, t->seq_notes[i]);
    if (is_drum(t))
        seq_out_track_off(t);                       /* the drum hits of the step: ended with it */
    t->seq_n = 0;
    t->seq_nm = 0;
    t->seq_hold = 0;
    t->slide_glide = 0;                             /* live MONO / LEG keys must not glide after it */
}
/* the seq notes sounding that end (bit i: seq_notes[i]) go, the others kept in order with their own ends */
static void seq_end_notes(track_t *t, uint32_t gone)
{
    uint32_t i, n = 0, m = 0;
    for (i = 0; i < t->seq_n; i++)
        if ((gone >> i) & 1u) {
            seq_note_end(t, t->seq_notes[i]);
        } else {
            m |= ((t->seq_nm >> i) & 1u) << n;
            t->seq_noff[n] = t->seq_noff[i];
            t->seq_notes[n++] = t->seq_notes[i];
        }
    t->seq_n = (uint8_t)n;
    t->seq_nm = (uint8_t)m;
    if (!n)
        t->seq_hold = 0;
}
/* once a block (seq_tick): the notes sounding with an end of their own (a step's ngate, seq/ngate.h) count down, a
 * note whose time is up ends (a TIE after it does not bring it back; seq_hold does not keep it). Nothing to do, and
 * nothing done, when no note has one */
static void seq_noffs(track_t *t, uint32_t adv)
{
    uint32_t i, gone = 0;
    for (i = 0; i < t->seq_n; i++)
        if ((t->seq_nm >> i) & 1u) {
            if (t->seq_noff[i] <= adv)
                gone |= 1u << i;
            else
                t->seq_noff[i] -= adv;
        }
    if (gone)
        FAST_CALL(seqev, seq_end_notes)(t, gone);
}
/* the step's GATE is up (seq_off): the notes sounding end, but those with an end of their own */
static void seq_gate_end(track_t *t)
{
    if (!t->seq_nm) {
        seq_release(t);
        return;
    }
    FAST_CALL(seqev, seq_end_notes)(t, ((1u << t->seq_n) - 1u) & ~(uint32_t)t->seq_nm);
    t->seq_off = 0xFFFFFFFFu;                       /* (the rest: their own ends) */
}
/* step s (as it plays) has just set the notes sounding: each one's own end from it (ngate), slen its length */
static void seq_own_ends(track_t *t, const step_t *s, uint32_t slen)
{
    uint32_t i, k, m = 0;
    for (i = 0; i < t->seq_n; i++) {
        uint32_t g = 0;
        for (k = 0; k < s->n && k < 4u; k++)
            if (s->note[k] == t->seq_notes[i]) {
                g = ngate_of(s, k);
                break;
            }
        if (g) {
            t->seq_noff[i] = slen * g / 128u;
            m |= 1u << i;
        }
    }
    t->seq_nm = (uint8_t)m;
}

static void seq_stop(void)
{
    uint32_t i;
#if FELUCCA_ARRANGER
    if (song.playing)
        srec_stop();                                /* SONG REC: the order played so far is the song */
    live_req = -1;
    live_now = 0;
#if FELUCCA_QCHAIN
    chain_n = 0;                                    /* STOP ends a quick chain */
#endif
#endif
#if FELUCCA_FILLS
    fill_held = 0;                                  /* STOP ends a fill, held or armed */
#if FELUCCA_LANE_FX
    lfx_eabs = SEQ_NONE;                            /* (no early lane decided for a step to come) */
#endif
    fill_arm = 0;
    fill_bar_on = 0;
#endif
    song.playing = 0;
    for (i = 0; i < NTRK; i++) {
        seq_release(&trk[i]);
        trk[i].rh_n = trk[i].rt_m = 0;               /* a recorded note held over the stop: as far as it got */
    }
    seq_out_all_off();                              /* MIDI OUT: STOP ends what is still on */
#if FELUCCA_MOTION || FELUCCA_PLOCK
    motion_end();                                  /* (auto_base.c: the patches back, the locks let go: SLOOP 2.4's too) */
#endif
#if FELUCCA_ARRANGER
    if (arrangement_clock.running) {
        arrangement_clock.running = 0;
        song_restore();                            /* back to the loop you were making */
    }
#endif
}

#if FELUCCA_CHANCE
#include "chance.c"            /* per-step chance (from Felucca 1.0) */
#endif
#if !FELUCCA_CHANCE
#define chance_drum_drop(t, s) 0
#endif
#include "gen.c"               /* the note generators: a layer played over the pattern (STEP > GEN) */

/* the velocity of note i of synth step s */
static FASTI(seqev) uint32_t step_vel(const step_t *s, uint32_t i)
{
    uint32_t base = (s->flags & SF_ACCENT) ? 127u : (s->vel ? s->vel : 96u);
    return lvl_vel((s->lvl >> (2u * i)) & 3u, base);
}

/* the notes sounding go on into step s: a TIE, or a carry step (SF_CARRY) that holds one of them */
static FASTI(seq) uint32_t seq_goes_on(const track_t *t, const step_t *s)
{
    uint32_t i, k;
    if (s->time == ST_TIE)
        return 1;
    if (s->time != ST_NOTE || !(s->flags & SF_CARRY) || s->rat)
        return 0;
    for (i = 0; i < t->seq_n; i++)
        for (k = 0; k < s->n; k++)
            if (s->note[k] == t->seq_notes[i])
                return 1;
    return 0;
}
/* a carry step s (SF_CARRY): its notes sounding go on (-> bit k: note k), the other notes sounding end. skip: its
 * notes not played here. A note with an end of its own still to come (seq_nm: an ngate in the step before) does not go
 * on: the carry step strikes it again, as note_span and the editor read it (its end a block late must not hold it on) */
static uint32_t seq_carry(track_t *t, const step_t *s, uint32_t skip)
{
    uint32_t i, k, n = 0, keep = 0;
    for (i = 0; i < t->seq_n; i++) {
        uint32_t x = t->seq_notes[i];
        for (k = 0; k < s->n && (s->note[k] != x || (((skip | keep) >> k) & 1u) || ((t->seq_nm >> i) & 1u)); k++)
            ;
        if (k < s->n) {
            keep |= 1u << k;
            t->seq_notes[n++] = (uint8_t)x;
        } else {
            FAST_CALL(seqev, seq_note_end)(t, x);
        }
    }
    t->seq_n = n;
    return keep;
}

/* a slide into step s on a POLY track (MONO / LEGATO glide in voice.c mono_play): note i of s, not sounding yet, takes the
 * voice of the nearest note still sounding from the step before that s does not hold on (used: those taken already) and
 * glides there; -> 1 done (voice.c trk_note_glide; no such voice: 0, the note starts as ever) */
static __attribute__((noinline)) int seq_slide_poly(track_t *t, const step_t *s, uint32_t i, uint32_t *used)   /* (rare: kept out of seq_step) */
{
    uint32_t j, k, best = 4u, bd = 128u, x = s->note[i];
    if (t->p[P_VOICE] != V_POLY)
        return 0;
    for (j = 0; j < t->seq_n && j < 4u; j++) {
        uint32_t o = t->seq_notes[j], dd = o > x ? o - x : x - o;
        for (k = 0; k < s->n && s->note[k] != o; k++)
            ;
        if (o == x)
            return 0;                                   /* (it sounds already: as ever) */
        if (k == s->n && !((*used >> j) & 1u) && dd < bd)
            best = j, bd = dd;
    }
    if (best == 4u || !trk_note_glide(t, t->seq_notes[best], x, step_vel(s, i)))
        return 0;
    *used |= 1u << best;
    return 1;
}
/* play one synth step: TIE extends, REST releases, NOTE (re)triggers; a SLIDE on the previous
 * step makes this one legato with a glide (acid style). skip: bit k = note k already sounds
 * from live recording (not triggered, not released here). len: the step's length (units). */
static FAST(seq) void seq_step(track_t *t, const step_t *s, uint32_t slen, uint32_t skip)
{
#if FELUCCA_QNT_SEQ
    step_t qs;                                      /* QNT SEQ: the step as it plays, snapped to the scale */
    if (qseq_on(t) && s->time == ST_NOTE && s->n) {
        skip |= FAST_CALL(seqev, qseq_step)(t, s, &qs);               /* (two notes snapping together: once) */
        s = &qs;
    }
#endif
    uint32_t i, j, gate = slen * (uint32_t)t->p[P_SGATE] / 128u, keep = 0, slid = 0;
    uint32_t slide_in = t->seq_hold && t->seq_n;
#if GEN_ON
    step_t nxs;                                     /* (the generator's merged step: GEN_NEXT's out without one unused) */
#endif
    const step_t *nx = GEN_NEXT(t, trk_next(t, t->seq_idx), &nxs);   /* (the next step as it plays: a TIE or a
                                                                             * carry keeps them) */
    if (s->time == ST_TIE) {
        if (t->seq_n) {
            t->seq_off = gate + slen / 2u;
            t->seq_hold = (s->flags & SF_SLIDE) != 0 || seq_goes_on(t, nx);   /* chains hold at any GATE / swing */
        }
        return;
    }
    if (s->time == ST_REST || !s->n) {
        seq_release(t);
        return;
    }
#if FELUCCA_CHANCE
    if (chance_drop(t, s)) {                        /* its chance says no: a REST, its ratchet hits too */
        seq_release(t);
        t->rat_done[0] = t->rat_done[1] = t->rat_done[2] = t->rat_done[3] = 3;
        return;
    }
#endif
    if (s->rat) {                                   /* ratchets: each hit its share of the step */
        uint32_t hits = 1u + ((s->rat >> 0) & 3u);
        for (i = 1; i < s->n; i++)
            if (1u + ((s->rat >> (2u * i)) & 3u) > hits)
                hits = 1u + ((s->rat >> (2u * i)) & 3u);
        gate /= hits;
    }
    if ((s->flags & SF_CARRY) && !s->rat) {
        keep = seq_carry(t, s, skip);               /* its notes sounding go on, the others end */
        slide_in = 0;
    }
    t->slide_glide = (uint8_t)slide_in;
    if (!slide_in && !keep)
        seq_release(t);
    for (i = 0; i < s->n; i++)
        if (roll_has(t, s->note[i]))
            skip |= 1u << i;                        /* (a roll plays it) */
    for (i = 0; i < s->n; i++)
        if (!(((skip | keep) >> i) & 1u)) {
            if (seq_arp(t)) {                       /* ARP on: the arp plays the step's notes while they last */
                arp_seq_on(t, s->note[i]);
                continue;
            }
            if (slide_in && FAST_CALL(seqev, seq_slide_poly)(t, s, i, &slid))
                ;                                   /* (POLY: a voice of the step before glides there) */
#if FELUCCA_CHORDPLUS
            else if (!slide_in)                     /* (STRUM: a chord step's notes one after the other) */
                trk_note_chord(t, s->note, s->n, i, step_vel(s, i));
#endif
            else
                trk_note_on(t, s->note[i], step_vel(s, i));
            if (!slide_in || !seq_out_held(t, s->note[i]))
                seq_out_on(t, s->note[i], step_vel(s, i));   /* (a slide into the same note: one MIDI note) */
        }
    if (slide_in)                                   /* release what is not held over */
        for (i = 0; i < t->seq_n; i++) {
            for (j = 0; j < s->n && s->note[j] != t->seq_notes[i]; j++)
                ;
            if (j == s->n)
                FAST_CALL(seqev, seq_note_end)(t, t->seq_notes[i]);
        }
    if (!keep)
        t->seq_n = 0;                               /* (seq_carry kept the ones going on) */
    for (i = 0; i < s->n; i++)
        if (!(((skip | keep) >> i) & 1u) && t->seq_n < 4u)
            t->seq_notes[t->seq_n++] = s->note[i];
    t->seq_off = gate;
    t->seq_hold = !s->rat && ((s->flags & SF_SLIDE) != 0 || seq_goes_on(t, nx));   /* next a TIE: keep the notes to it */
    seq_own_ends(t, s, slen);                       /* (a note with an end of its own: seq_noffs) */
}
/* a muted synth step (auto.h AUTO_SMUTE): a rest for the notes it strikes, but the notes a carry step (SF_CARRY) holds through it, sounding already,
 * go on (the user, 2026-11-01: muting a step must not cut the notes that began before it) */
static void seq_muted_step(track_t *t, const step_t *s, uint32_t slen)
{
    uint32_t i, k, hold = 0;
    if ((s->flags & SF_CARRY) && !s->rat)
        for (k = 0; k < s->n && k < 4u; k++)
            for (i = 0; i < t->seq_n; i++)
                if (t->seq_notes[i] == s->note[k])
                    hold |= 1u << k;
    if (hold)
        FAST_CALL(seqx, seq_step)(t, s, slen, ~hold & 0xFu);         /* (only the held notes: the struck ones skipped) */
    else
        seq_release(t);
}

#if !FELUCCA_ENERGY
#define EN_STEP(t, s, idx) (s)                       /* (the step as ENERGY's band plays it: macro.c) */
#define EN_CUR(s) (s)
#endif
#if FELUCCA_DRUM_ACCENT
/* a hit's velocity on drum step s: its ACCENT lane's step raises it by the ACCENT amount (drums.c dacc_vel; a lock or
 * motion of the amount is in p[] already: auto_step ran); the ACCENT lane's sequencer muted (seq_mute.c): no accent */
#define DACC_VEL(v, s) dacc_vel((v), smute_lane_on(DRUM_ACC) ? 0u : (s)->acc, TDRUM->p[P_DACC])
#else
#define DACC_VEL(v, s) (v)
#endif
#if FELUCCA_LANE_FX
#include "lane_fx.c"          /* the drum lanes' FX: ROLL CHANCE FILL NUDGE (a black key held) */
#define LFX_LEFT() ((uint32_t)lfx_out | lfx_man)    /* (lanes drum_step's ratchets leave: silent, or played by lane_fx.c) */
#else
#define LFX_LEFT() 0u
#endif
/* play one drum step: each lane a hit (skip: lanes already played by live recording, or rolling) */
static void drum_step(track_t *t, const dstep_t *s, uint32_t skip)
{
    uint32_t l, m = dstep_mask(s) & ~skip & ~roll_lanes(t) & ~(uint32_t)smute_lane & ~STEP_MUTED_LANES(t);   /* (a muted lane, a muted
                                                     * hit: no hit, no MIDI) */
    smute_lhits |= dstep_mask(s) & ~skip & (uint32_t)smute_lane;   /* (a muted lane's key flashes: something to unmute) */
    seq_out_track_off(t);                           /* the last step's hits end here */
#if FELUCCA_LANE_FX
    m = lfx_step(t, s, m);                             /* (its lanes' FX: silent, late, early, rolled) */
#endif
    for (l = 0; m; l++, m >>= 1)
        if (m & 1u) {
            uint32_t v = DACC_VEL(lvl_vel(dstep_lvl(s, l), 100), s);   /* (the ACCENT lane's step: every hit raised) */
            FAST_CALL(seqx, trk_note_on)(t, DLANE_NOTE(l), v);
            FAST_CALL(seqx, seq_out_on)(t, LANE_NOTE_OF(l), v);
        }
}

/* ratchets: the further hits of the playing step's notes / lanes, each at its share of the step */
static void seq_ratchets(track_t *t, uint32_t into, uint32_t slen)
{
    uint32_t i;
    if (smute_trk_on(trk_index(t)))
        return;                                     /* (the track's sequencer muted: no further hit) */
#if FELUCCA_LANE_FX
    if (is_drum(t))
        lfx_ahead(t, t->seq_idx, into, slen);   /* (the next step's early lanes, whatever this one plays) */
#endif
#if SEQ_SKIP
    if (seq_skip[trk_index(t) % NTRK])
        return;                                     /* (its condition or fill failed: no hit at all) */
#endif
    if (is_drum(t)) {
#if FELUCCA_CHANCE
        if (chance_out[trk_index(t) % NTRK])
            return;                                 /* (its chance said no: no hit at all) */
#endif
        const dstep_t *s = EN_CUR(GEN_DPLAYING(t));     /* (a generator's step: as it fired, gen.c) */
        uint32_t m = dstep_mask(s) & ~roll_lanes(t) & ~(uint32_t)smute_lane & ~STEP_MUTED_LANES(t) & ~LFX_LEFT();
#if FELUCCA_LANE_FX
        lfx_tick(t, s, into, slen);                 /* (the lanes rolled or nudged: lane_fx.c) */
#endif
        for (i = 0; m; i++, m >>= 1) {
            uint32_t hits = 1u + dstep_rat(s, i), h, done;
            if (!(m & 1u) || hits == 1u)
                continue;
            h = into * hits / slen;
            done = (t->rat_lanes >> (2u * i)) & 3u;
            if (h > done && h < hits) {
                t->rat_lanes = (t->rat_lanes & ~(3u << (2u * i))) | h << (2u * i);
                ev_at(into - h * slen / hits);
                FAST_CALL(seqx, trk_note_on)(t, DLANE_NOTE(i), DACC_VEL(lvl_vel(dstep_lvl(s, i), 100), s));
                FAST_CALL(seqx, seq_out_on)(t, LANE_NOTE_OF(i), DACC_VEL(lvl_vel(dstep_lvl(s, i), 100), s));
            }
        }
        return;
    }
    {
        const step_t *s = GEN_PLAYING(t);           /* (a generator's step: as it fired, gen.c) */
        uint32_t dup = 0;
#if FELUCCA_QNT_SEQ
        step_t qs;                                  /* QNT SEQ: the notes as seq_step played them */
#endif
        if (s->time != ST_NOTE || !s->rat || STEP_MUTED_SYN(t))
            return;                                 /* (a muted note: no further hit either) */
#if FELUCCA_QNT_SEQ
        if (qseq_on(t)) {
            dup = FAST_CALL(seqev, qseq_step)(t, s, &qs);
            s = &qs;
        }
#endif
        for (i = 0; i < s->n; i++) {
            uint32_t hits = 1u + ((s->rat >> (2u * i)) & 3u), h;
            if (hits == 1u || roll_has(t, s->note[i]) || ((dup >> i) & 1u) || seq_arp(t))
                continue;                           /* (ARP on: the arp plays the note on its own grid) */
            h = into * hits / slen;
            if (h > t->rat_done[i] && h < hits) {
                uint32_t j;
                t->rat_done[i] = (uint8_t)h;
                ev_at(into - h * slen / hits);
                FAST_CALL(seqev, trk_note_off)(t, s->note[i]);
                FAST_CALL(seqx, trk_note_on)(t, s->note[i], step_vel(s, i));
                FAST_CALL(seqx, seq_out_on)(t, s->note[i], step_vel(s, i));
                t->seq_off = slen / hits * (uint32_t)t->p[P_SGATE] / 128u;
                for (j = 0; j < t->seq_n && t->seq_notes[j] != s->note[i]; j++)
                    ;
                if (j == t->seq_n && t->seq_n < 4u)
                    t->seq_notes[t->seq_n++] = s->note[i];   /* (its gate ends it) */
            }
        }
    }
}

/* a step of a track whose sequencer is muted (seq_mute.c): it plays nothing and releases nothing: the notes sounding end
 * at their own gates (a tie chain's hold let go), the drum hits' MIDI notes end with the step as ever. The recording's
 * held note follows the grid as on any step */
static void smute_step(track_t *t, uint32_t idx, uint32_t len, uint32_t abs)
{
    t->rskip_lanes = 0;
    t->rskip_n = 0;
    if (is_drum(t)) {
        smute_lhits |= dstep_mask(&t->dstep[idx]);  /* (its keys flash: something to unmute) */
        seq_out_track_off(t);
        return;
    }
    if (t->step[idx].time == ST_NOTE && t->step[idx].n)
        smute_thits |= (uint8_t)(1u << trk_index(t));
    FAST_CALL(seqx, rec_hold)(t, idx, len, abs);
    t->seq_hold = 0;
}

#if SL24_STEPX || FELUCCA_COND
/* SLOOP 2.4 (isod89/sloop-fm1 8d3823f, seq.c seq_tick, GPL-3.0-only). With MICRO the steps fire in order, one a
 * block at most, each at its nudged time (1/64 of a step early or late): the step after the last one played
 * (seq_abs) is due when the grid is in its own step past its nudge, or, nudged early, in the previous grid step
 * past (length - |nudge|). So a step is never skipped or played twice, whatever its neighbours' nudges (two that
 * cross play in order, a block apart). Ratchets and the recording stay on the grid (rec_target); the ratchets
 * are timed from where the step fired. A DIV change waits for the next step of the new grid. With FILLS a step
 * whose condition fails plays as a REST (no lock either); with PLOCK its locks take hold before its notes, after
 * motion recording's values (the lock wins on its step). */
static void seq_tick(track_t *t, uint32_t adv)
{
    uint32_t len = trk_len(t), into, slen, abs, idx, nabs, fire;
    int32_t rel;
    if (t->seq_nm)
        seq_noffs(t, adv);                           /* (notes with an end of their own: a step's ngate) */
    if (t->seq_n && !t->seq_hold) {
        if (t->seq_off <= adv)
            seq_gate_end(t);
        else
            t->seq_off -= adv;
    }
    if (!song.playing)
        return;
    abs = trk_grid(t, &into, &slen);
#if FELUCCA_MICRO
    {
        uint32_t div = (uint32_t)t->p[P_SDIV] % NDIV_STEP, ti = trk_index(t) % NTRK;
        if (t->seq_abs != SEQ_NONE && div != seq_den[ti])
            t->seq_abs = abs;                        /* DIV changed: the next step of the new grid plays */
        seq_den[ti] = (uint8_t)div;
    }
    fire = 0;
    if (t->seq_abs == SEQ_NONE) {                    /* PLAY: the step the grid is in (nudged late: once there) */
        nabs = abs;
        fire = micro_units(t, nabs, slen) <= (int32_t)into;
    } else {
        int32_t mu;
        nabs = t->seq_abs + 1u;
        mu = micro_units(t, nabs, slen);
        if (abs == nabs)
            fire = mu <= (int32_t)into;              /* its own step: past its nudge (early: due already) */
        else if (abs + 1u == nabs)
            fire = mu < 0 && (int32_t)slen + mu <= (int32_t)into;   /* the step before: nudged early into it */
        else if ((int32_t)(abs - nabs) > 0)
            fire = 1;                                /* the grid jumped ahead: catch up, a step a block */
        /* (abs + 1 == seq_abs: SWING turned up inside a played odd step: nothing until the grid is back) */
    }
#else
    if (t->seq_abs != SEQ_NONE && abs + 1u == t->seq_abs)
        abs = t->seq_abs;                            /* SWING turned up inside a played odd step */
    nabs = abs;
    fire = abs != t->seq_abs;                        /* a new step: one a block at most */
#endif
    if (fire)
        t->seq_abs = nabs;
#if FELUCCA_MICRO                                    /* units since the step playing fired (its nudge) */
    if (t->seq_abs == abs)
        rel = (int32_t)into - micro_units(t, abs, slen);
    else if (t->seq_abs == abs + 1u)
        rel = (int32_t)into - ((int32_t)slen + micro_units(t, abs + 1u, slen));
    else
        rel = (int32_t)into;
    if (rel < 0)
        rel = 0;
#else
    rel = (int32_t)into;
#endif
    if (fire) {
#if FELUCCA_PATTERNS
        if ((pat_staged >> trk_index(t)) & 1u)
            len = pat_switch(t, nabs, len);          /* a launched pattern takes over here (pat.c) */
#endif
        trk_loop_fit(t);
        idx = trk_idx(t, nabs);
        t->seq_idx = (uint16_t)idx;
        t->rat_done[0] = t->rat_done[1] = t->rat_done[2] = t->rat_done[3] = 0;
        t->rat_lanes = 0;
        if (idx == trk_top(t)) {
            t->pass++;                               /* a new pass of the loop (recording: one undo) */
#if FELUCCA_COND
            cond_pass(trk_index(t));                 /* (the step conditions' loop count, auto.c) */
#endif
        }
        if (erasing(t))
            FAST_CALL(seqev, erase_step)(t, idx);                      /* EDIT + key held: gone as it passes */
        ev_at((uint32_t)rel);                        /* (following a clock: its sample in the block) */
#if !SEQ_SKIP
        (void)auto_step(t, idx);                     /* (auto.c: its events before its notes) */
#else
        seq_skip[trk_index(t) % NTRK] = (uint8_t)!auto_step(t, idx);   /* (auto.c: its events before its notes) */
        if (seq_skip[trk_index(t) % NTRK]) {         /* its condition or fill fails: as a REST, its locks skipped */
            t->rskip_lanes = 0;
            t->rskip_n = 0;
            if (!is_drum(t)) {
                FAST_CALL(seqx, rec_hold)(t, idx, len, nabs);
                seq_release(t);
            }
        } else
#endif
        if (smute_trk_on(trk_index(t))) {            /* its sequencer muted: the step plays nothing */
            smute_step(t, idx, len, nabs);
        } else if (is_drum(t)) {
            uint32_t skip = t->rskip_abs == nabs ? t->rskip_lanes : 0u;
            t->rskip_lanes = 0;
            const dstep_t *ds = GEN_DFIRE(t, idx);   /* (the step as it plays: a generator over it, gen.c) */
            if (!chance_drum_drop(t, ds))
                drum_step(t, EN_STEP(t, ds, idx), skip);   /* (ENERGY's band: macro.c) */
        } else {
            const step_t *s = GEN_FIRE(t, idx);     /* (the step as it plays: a generator over it, gen.c) */
            uint32_t skip = 0, i, k;
            FAST_CALL(seqx, rec_hold)(t, idx, len, nabs);
            if (t->rskip_n && t->rskip_abs == nabs)
                for (i = 0; i < s->n; i++)
                    for (k = 0; k < t->rskip_n; k++)
                        if (s->note[i] == t->rskip[k])
                            skip |= 1u << i;
            t->rskip_n = 0;
            if (STEP_MUTED_SYN(t))
                seq_muted_step(t, s, slen);         /* (a muted note: the step a rest, auto.h AUTO_SMUTE; the notes carried through it go on) */
            else
                FAST_CALL(seqx, seq_step)(t, s, slen, skip);
        }
    }
    if (t->seq_abs != SEQ_NONE)
        seq_ratchets(t, (uint32_t)rel, slen);
}
#else
static void seq_tick(track_t *t, uint32_t adv)
{
    uint32_t len = trk_len(t), into, slen, abs, idx;
    if (t->seq_nm)
        seq_noffs(t, adv);                           /* (notes with an end of their own: a step's ngate) */
    if (t->seq_n && !t->seq_hold) {
        if (t->seq_off <= adv)
            seq_gate_end(t);
        else
            t->seq_off -= adv;
    }
    if (!song.playing)
        return;
    abs = trk_grid(t, &into, &slen);
    {
        uint32_t div = (uint32_t)t->p[P_SDIV] % NDIV_STEP;
        if (t->seq_abs != SEQ_NONE && div != t->seq_den)
            t->seq_abs = abs;                        /* DIV changed: the next step of the new grid plays */
        t->seq_den = (uint8_t)div;
    }
    if (t->seq_abs != SEQ_NONE && abs + 1u == t->seq_abs)
        abs = t->seq_abs;                            /* SWING turned up inside a played odd step */
    if (abs != t->seq_abs) {                         /* a new step: one a block at most */
        t->seq_abs = abs;
#if FELUCCA_PATTERNS
        if ((pat_staged >> trk_index(t)) & 1u)
            len = pat_switch(t, abs, len);          /* a launched pattern takes over here (pat.c) */
#endif
        trk_loop_fit(t);
        idx = trk_idx(t, abs);
        t->seq_idx = (uint16_t)idx;
        t->rat_done[0] = t->rat_done[1] = t->rat_done[2] = t->rat_done[3] = 0;
        t->rat_lanes = 0;
        if (idx == trk_top(t)) {
            t->pass++;                               /* a new pass of the loop (recording: one undo) */
#if FELUCCA_COND
            cond_pass(trk_index(t));                 /* (the step conditions' loop count, auto.c) */
#endif
        }
        if (erasing(t))
            FAST_CALL(seqev, erase_step)(t, idx);                      /* EDIT + key held: gone as it passes */
#if FELUCCA_AUTO
        (void)auto_step(t, idx);                     /* (auto.c: its events before its notes) */
#endif
        ev_at(into);                                 /* (following a clock: its sample in the block) */
        if (smute_trk_on(trk_index(t))) {
            smute_step(t, idx, len, abs);
        } else if (is_drum(t)) {
            uint32_t skip = t->rskip_abs == abs ? t->rskip_lanes : 0u;
            t->rskip_lanes = 0;
            const dstep_t *ds = GEN_DFIRE(t, idx);   /* (the step as it plays: a generator over it, gen.c) */
            if (!chance_drum_drop(t, ds))
                drum_step(t, EN_STEP(t, ds, idx), skip);   /* (ENERGY's band: macro.c) */
        } else {
            const step_t *s = GEN_FIRE(t, idx);     /* (the step as it plays: a generator over it, gen.c) */
            uint32_t skip = 0, i, k;
            FAST_CALL(seqx, rec_hold)(t, idx, len, abs);
            if (t->rskip_n && t->rskip_abs == abs)
                for (i = 0; i < s->n; i++)
                    for (k = 0; k < t->rskip_n; k++)
                        if (s->note[i] == t->rskip[k])
                            skip |= 1u << i;
            t->rskip_n = 0;
            if (STEP_MUTED_SYN(t))
                seq_muted_step(t, s, slen);         /* (a muted note: the step a rest, auto.h AUTO_SMUTE; the notes carried through it go on) */
            else
                FAST_CALL(seqx, seq_step)(t, s, slen, skip);
        }
    }
    seq_ratchets(t, into, slen);
}
#endif

/* FM6 takes a channel's controllers its own way (eng_fm6.c fm6_midi_expr: its DX7 bend range, the wheel /
 * foot / breath / aftertouch routing, the portamento pedal), and CC 5 sets an FM6 part's portamento time
 * (as Melodee and Dexed). Every part keeps the state, so a part switched to FM6 starts where the controllers are */
#define MIDI_EXPR_HOOK(t, c) fm6_midi_expr((uint32_t)((t) - trk), (c)->bend, (c)->wheel, (c)->foot, (c)->breath, \
                                           (c)->press, (c)->porta)
#define MIDI_CC_HOOK(ch, cc, v) midi_cc_fm6((ch), (cc), (v))
static uint32_t midi_targets(uint32_t ch);
static void midi_cc_fm6(uint32_t ch, uint32_t cc, uint32_t v)
{
    uint32_t i, mask;
    if (cc != 5u)
        return;
    mask = midi_targets(ch);
    for (i = 0; i < NPART; i++)
        if ((mask & (1u << i)) && ENG_IS(ENGINES[trk[i].engine % NENGINES], FM6))
            fm6_midi_ptime(i, v);
}
#include "ednote.c"                                /* notes played from the web editor (editor protocol v14) */
#include "../io/midi/midi_control.c"          /* notes, sustain, bend, mod wheel, panic (from Melodee) */

#include "../io/midi/clock_sync.c"           /* MIDI clock in (GLO > SYSTEM SYNC) */
#include "../io/midi/clock_out.c"            /* MIDI clock out (HOME menu CLOCK OUT; FELUCCA_MIDI_CLKOUT) */

/* everything that happens between two rendered blocks: transport, input, the steps of every
 * track at the clock, the click, the rolls and the arps; then the clock moves on by n samples
 * (following an external clock: the clock is set to it after the MIDI input, clock_sync.c) */
#if DUAL_TIMES && (defined(__PI32V2__) || defined(__EMSCRIPTEN__))   /* (SYSTEM > CPU TIMES' EVT: the events' time; the host tests: no timer) */
static void events_block_(uint32_t n);
static FAST(seqev) void events_block(uint32_t n)
{
    uint32_t t0 = DUAL_TM_EVT_IN();
    events_block_(n);
    DUAL_TM_EVT_OUT(t0);
}
#define events_block events_block_
#endif
static FAST(seqev) void events_block(uint32_t n)
{
    uint32_t i, pr, adv = n * (uint32_t)song.g[G_BPM], ext;
    if (clk_nudge)                                    /* (the TEMPO page's nudge: an external clock overrides adv below) */
        adv = (uint32_t)((int32_t)adv + (((int32_t)adv * clk_nudge) >> 8));   /* (q8: 10 = 3.9 %, no divide) */
    undo_isr = 1;                                    /* (undo.c: the ISR's own marks switch no IRQ) */
    ASTAGE(0x20);
    ev_map.on = 0;
    seq_out_check();                                  /* MIDI OUT back to KEYS, or a channel changed: they end */
    sync_select(SYNC_NOW());                          /* the clock followed: TRS, USB or none */
    ext = sy.src != 0u;
    if (ext && transport_req) {
        sync_local(transport_req);                    /* PLAY: at the clock's next tick */
        if (transport_req == 1u)
            transport_req = 0;
    }
    if (transport_req == 1u) {
        transport_req = 0;
        if (ft_on) {
            FAST_CALL(seqev, ft_close)();                             /* (PLAY from elsewhere: the editor) */
#if FELUCCA_REC_MODES
        } else if (ci_on) {
            ci_on = 0;                              /* PLAY again during the count-in: back to armed */
        } else if (rec_wait && rec_count && !song.playing && !ext && !(FAST_CALL(seqev, project_empty)() && !rec_tempo)) {
            ci_on = 1;                              /* COUNT: one bar of clicks first (below) */
            ci_u = 0;
            ci_beat = 0;
            click_note(77u, CLICK_VEL_BAR);
#endif
        } else {
            FAST_CALL(seqev, seq_start)();
            if (rec_wait && song.playing)
                FAST_CALL(seqev, rec_begin)();                        /* PLAY while armed: record from the top */
        }
    } else if (transport_req == 2u) {
        FAST_CALL(seqev, seq_stop)();
        transport_req = 0;
        song.rec = 0;                               /* STOP ends the take (and the wait) */
        rec_wait = 0;
        if (ft_on) {
            ft_on = 0;                              /* a free take: dropped */
            ft_bars = 0xFF;
        }
    }
#if FELUCCA_REC_MODES
    if (ci_on) {                                    /* the count-in: 4 beats at the tempo, then go */
        if (!rec_wait || song.playing) {
            ci_on = 0;                              /* (REC cancelled it, or it started some other way) */
        } else {
            uint32_t b;
            ci_u += n * (uint32_t)song.g[G_BPM];
            b = ci_u / BEAT_U;
            if (b >= 4u) {
                ci_on = 0;
                FAST_CALL(seqev, seq_start)();
                if (song.playing)
                    FAST_CALL(seqev, rec_begin)();
            } else if (b != ci_beat) {
                ci_beat = (uint8_t)b;
                click_note(76u, CLICK_VEL_BEAT);
            }
        }
    }
#endif
    if (rec_wait && song.playing)
        FAST_CALL(seqev, rec_begin)();                                /* started some other way: record now */
    ft_block();
#if FELUCCA_ARRANGER
    if (song.playing && arrangement_clock.running) {
        int scene = arr_next(&arrangement_clock, &arrangement, FS);
        if (scene == ARR_DONE) {
            arrangement_clock.running = 1;          /* (arr_next cleared it: seq_stop brings the loop back) */
            FAST_CALL(seqev, seq_stop)();
        }
        else if (scene >= 0) {
            FAST_CALL(seqev, arrangement_apply)((uint32_t)scene);
            if (live_req == (int8_t)scene) {
                live_req = -1;                      /* (a part key's jump: its scene was staged by the UI, now played) */
                live_now = 0;
            }
            FAST_CALL(seqev, seq_reset_tracks)(arrangement_clock.phase);   /* (the remainder: exactly on the bar) */
            seq_loops_drop();
        }
    } else if (song.playing) {
        live_block();
    }
#endif
#if FELUCCA_FILLS
    fill_block();                                     /* a new bar: the armed fill bar (seq24.c) */
#endif
    pr = panic_req;
    panic_req = 0;
    for (i = 0; i < NTRK; i++) {
        track_t *t = &trk[i];
        if ((pr >> i) & 1u) {
            FAST_CALL(seqev, midi_forget_track)(i);
            if (t->pold) {                            /* (SLOOP 2.6) a sound loaded: the notes keep sounding as they */
#if FELUCCA_CHORDPLUS                                 /* are and fade out with the old sound (voice.c sound_change): */
                FAST_CALL(seqev, strum_cancel)(t, 0, 1);                /* no release cut short or played with the new sound's */
#endif
                t->nmono = 0, t->mono_note = 0, t->xp_n = 0;
            } else {
                FAST_CALL(seqev, trk_all_off)(t);
            }
            seq_out_track_off(t);                     /* (MIDI OUT: what this track sent ends too) */
            t->bend_target = t->bend_q8 = t->wheel_target = t->wheel_q8 = 0;
            t->nheld = 0;
            t->arp_phys = 0;
            t->arp_note = 0;
            t->arp_prev = 0;                          /* (trk_all_off ended it) */
        }
        if (i < NPART)
            engine_block(t);                          /* engine switch: fade, then switch (voice.c) */
        /* ARP turned off, or HOLD released with no key down: drop the latched chord */
        if ((t->armp && !t->p[P_AMODE]) || (t->aholdp && !t->p[P_AHOLD] && !t->arp_phys)) {
            t->nheld = 0;
            if (!t->p[P_AMODE])
                t->arp_phys = 0;
            if (t->arp_note) {
                FAST_CALL(seqev, trk_note_off)(t, t->arp_note);
                FAST_CALL(seqev, seq_out_off)(t, t->arp_note);
                t->arp_note = 0;
            }
        }
        t->armp = t->p[P_AMODE];
        t->aholdp = t->p[P_AHOLD];
    }
    ASTAGE(0x21);
    keyboard_block();
    ASTAGE(0x22);
    {
    uint32_t guard = 0;
    ednote_block();                                   /* the web editor's notes (ednote.c) */
    while (mi_r != mi_w) {                            /* USB-MIDI (and TRS) in */
        LOOP_GUARD(0x22, guard, 2u * MQ)
        uint32_t pkt = midi_in_q[mi_r % MQ], st = (pkt >> 8) & 0xF0u, ch = (pkt >> 8) & 0x0Fu;
        uint32_t d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu;
        if (st == 0xF0u) {                            /* clock, transport, song position (clock_sync.c) */
            if (FELUCCA_MIDI_CLOCK && (UA_HOST_ON || song.g[G_SYNC] != SYNC_INT))   /* (registry.h; sy_allowed) */
                sync_msg((pkt >> 8) & 0xFFu, d1, d2, midi_in_t[mi_r % MQ], midi_in_src[mi_r % MQ]);
            mi_r++;
            continue;
        }
        mi_r++;
        if (midi_in_dropped(st, d2))
            continue;                                 /* IN = CLOCK: no notes (the note offs still end what was held) */
        FAST_CALL(seqev, midi_event)(st, ch, d1, d2);
    }
    }
    ext = FELUCCA_MIDI_CLOCK && sy.src != 0u;         /* (a START may have chosen it) */
    if (ext) {
        uint32_t a = sync_follow(n);                  /* the clock where the external one will be when heard */
        if (song.playing)
            adv = a;                                  /* (stopped: the arp and rolls at the tempo shown) */
    } else {
        adv = clk_jog_take(adv);                      /* (the NUDGE knob's 1 ms clicks; an external clock: its offset) */
    }
    clk_blk = adv;                                   /* (the synced LFOs this block: voice.c lfo_inc) */
    for (i = 0; i < NTRK; i++) {
        ASTAGE(0x30 + i);
        seq_tick(&trk[i], adv);
    }
    ASTAGE(0x24);
    click_tick();
    ASTAGE(0x25);
    roll_block(adv);
    for (i = 0; i < NPART; i++) {
        ASTAGE(0x40 + i);
        arp_tick(&trk[i], adv);
    }
    ASTAGE(0x27);
    clko_block(n, adv, ext);                          /* MIDI clock out: the ticks of this block, timed as heard */
    DLFO_BLOCK();                                     /* (the drum lanes' LFOs stopped: lane_play.c, no tick otherwise) */
    if (song.playing) {
        song.tick++;
        if (!ext) {
            clk_pos += adv;
            uint32_t guard = 0;
            while (clk_pos >= BEAT_U) {
                LOOP_GUARD(0x28, guard, 1000u)
                clk_pos -= BEAT_U;
                clk_beat++;
            }
        }
#if FELUCCA_ARRANGER
        arr_elapse(&arrangement_clock, adv, 1u);      /* (units: n x BPM, or what the external clock moved) */
#endif
    }
#if FELUCCA_CHORDPLUS
    ASTAGE(0x29);
    ev_ofs = 0;
    strum_block(n);                                   /* (voice.c: the strummed notes due) */
#endif
    ev_map.on = 0;
    ev_ofs = 0;
    undo_isr = 0;
    ASTAGE(0x2F);
}
#if DUAL_TIMES && (defined(__PI32V2__) || defined(__EMSCRIPTEN__))
#undef events_block
#endif
