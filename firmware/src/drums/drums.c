/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* GM drum part (track 4): the SAMPLE engine's KIT set (General MIDI percussion map,
 * tools/gen_samples.py GM_KIT), played by its step pattern, the keys when track 4
 * is selected, and its own MIDI channel (GLO -> DRUMS, default 10). Its own voices
 * (outside the parts' voice budget). One-shots: note-offs are ignored; a closed or
 * pedal hi-hat chokes the open one. LEVEL: GLO > DRUMS (G_DRLVL); the sends: each lane's (drum_sends.c);
 * PAN and MUTE: the drum track's P_PAN / P_MUTE. Rendered from the audio ISR. */
#define NDRUM 10                /* a voice a lane (DRUM_LANES): 6 for 10 lanes cut 341 hits and ran 53 dry in 13 s on black, 2026-11-05 */
#include "synth/drum_synth.c"       /* synthesised kits (DS_KITS) */
/* P_E0 was unused on the drum track: it holds the kit. 0..4: the GM sample kit and its four
 * treatments (as before: old projects keep their kit), 5..36: the synthesised kits, 37 / 38: X0X's 909 and 808
 * (drum_x0x.c; registry.h). Every build knows every kit UID, built or not. */
#define DRUM_SAMPLED 5u
#define DRUM_SYNTH_END (DRUM_SAMPLED + DS_NKITS)   /* the synthesised kits: DRUM_SAMPLED .. DRUM_SYNTH_END - 1, and 47.. */
#define DRUM_KITS (DRUM_UID_XKIT + DS_NXKITS)     /* every kit UID */
_Static_assert(DRUM_SYNTH_END == DRUM_UID_X909, "kit UIDs: the X0X kits follow the synthesised ones");
_Static_assert(DRUM_UID_XSTYLE + DRUM_NXSTYLE == DRUM_UID_XKIT, "kit UIDs: the extra synthesised kits follow the X0X ones");
#define DRUM_IS_SYNTH(k) (((k) >= DRUM_SAMPLED && (k) < DRUM_SYNTH_END) || ((k) >= DRUM_UID_XKIT && (k) < DRUM_KITS))
#if DS_NXKITS
static const uint8_t DS_XKIT_BUILT[DS_NXKITS] = {DS_XKIT_BUILT_LIST};      /* (registry.h: each its builder item) */
static const uint8_t DS_XKIT_STANDIN[DS_NXKITS] = {DS_XKIT_STANDIN_LIST};  /* the DS_KITS kit it plays when not built */
#endif
/* a synthesised kit's table by its UID (DRUM_IS_SYNTH; built: drum_kit_of). Without the 32 kits only 47.. are built:
 * their table alone, so DS_KITS is left out of the image (KAWA or PLAITS alone) */
static FASTI(seq) FAST_OOL(seq) const dkit_t *ds_kit(uint32_t k)
{
#if DS_NXKITS
    if (!FELUCCA_DRUM_SYNTH || k >= DRUM_UID_XKIT)
        return &DS_XKITS[k >= DRUM_UID_XKIT ? k - DRUM_UID_XKIT : 0u];   /* (DRUM_IS_SYNTH: k < DRUM_KITS) */
#endif
    return &DS_KITS[k - DRUM_SAMPLED];
}
/* the drum lanes' sources by name (ui_drums.c SRC: KIT, the track's; USR1..3; then every kit UID; every build has the
 * lanes' pages, drum_edit.c DL_ANY: SOUND 3, their sends, at least); the kits' names (DRUM_KIT_NAMES) are its tail:
 * one table for both */
#define DRUM_SRC_HEAD 4u
#if FELUCCA_SD_LANES && !FELUCCA_DRUM_USR
#define DRUM_SRC_1 "SD"                                 /* (SRC's place 1: the lane's sample on the card, dsnd_desc.c DL_SD_IX) */
#else
#define DRUM_SRC_1 "USR1"
#endif
static const char *const DRUM_SRC_NAMES[] = {
    "KIT", DRUM_SRC_1, "USR2", "USR3",
    "ACOUSTIC", "DEEP", "TIGHT", "BRIGHT", "DUST", DS_KIT_NAME_LIST, "X0X 909", "X0X 808",
    "X9 TECH", "X9 HOUSE", "X9 UKG", "X9 ACID", "X8 TRAP", "X8 BOOM", "X8 ELEC", "X8 MIAMI",   /* (their styles) */
    DS_XKIT_NAME_LIST,                                    /* (47..: the synthesised kits after them) */
#if FELUCCA_DRUM_KITS && DRUM_SRC_HEAD                /* Optimist: then the X0X voices a lane can play (drum_edit.c */
#if FELUCCA_DRUM_X909                                 /* DL_X909 / DL_X808), those of the machines built */
    "X9 BD", "X9 SD", "X9 LT", "X9 MT", "X9 HT", "X9 RS", "X9 CP", "X9 CH", "X9 OH",
#if X909_HAS_CYM
    "X9 CR", "X9 RD",
#endif
#endif
#if FELUCCA_DRUM_X808
    "X8 BD", "X8 SD", "X8 LT", "X8 MT", "X8 HT", "X8 LC", "X8 MC", "X8 HC", "X8 RS", "X8 CL",
    "X8 MA", "X8 CP", "X8 CB", "X8 CH", "X8 OH", "X8 CY",
#endif
#endif
};
#define DRUM_KIT_NAMES (DRUM_SRC_NAMES + DRUM_SRC_HEAD)
/* the X0X voices in DRUM_SRC_NAMES after the kits: the 909's (CR RD with its cymbal samples), then the 808's */
#define DRUM_SRC_X909N (FELUCCA_DRUM_KITS && DRUM_SRC_HEAD && FELUCCA_DRUM_X909 ? (X909_HAS_CYM ? 11u : 9u) : 0u)
#define DRUM_SRC_X808N (FELUCCA_DRUM_KITS && DRUM_SRC_HEAD && FELUCCA_DRUM_X808 ? 16u : 0u)
static const char *const DRUM_KIT_STYLES[] = {"STUDIO", "SOFT", "PUNCHY", "BRIGHT", "DUSTY", DS_KIT_STYLE_LIST
#if DRUM_X0X                                      /* (read through drum_kit(): only a built kit's) */
                                              , "TR-909 MODEL", "TR-808 MODEL", "909 TECHNO", "909 HOUSE", "909 GARAGE",
                                              "909 ACID", "808 TRAP", "808 BOOM", "808 ELECTRO", "808 MIAMI"
#else
                                              , "", "", "", "", "", "", "", "", "", ""   /* (37..46 never read here) */
#endif
                                              , DS_XKIT_STYLE_LIST
};
_Static_assert(sizeof DRUM_SRC_NAMES / sizeof DRUM_SRC_NAMES[0] ==
               DRUM_SRC_HEAD + DRUM_KITS + DRUM_SRC_X909N + DRUM_SRC_X808N, "a name per kit UID, then the X0X voices");
/* the kits of this build (registry.h): a kit UID not built plays a stand-in (the parameter keeps the UID: a project
 * goes back to a full build as it was). Sampled <-> synthesised: the other source's first kit; X0X 909 / 808: the
 * synthesised 909 / 808, else the first sampled kit. The 32 kits, KAWA and PLAITS are drum synths of their own (registry.h
 * DRUM_DS): without the 32 kits, KAWA and PLAITS play the first kit built */
#define DRUM_SFIRST (DRUM_SMASK & 1 ? 0u : DRUM_SMASK & 2 ? 1u : DRUM_SMASK & 4 ? 2u : DRUM_SMASK & 8 ? 3u : 4u)
#define DRUM_XFIRST (FELUCCA_DRUM_X909 ? DRUM_UID_X909 : DRUM_UID_X808)   /* (an X0X-only build's kit) */
#define DRUM_XKFIRST (DRUM_UID_XKIT + DS_XKIT_FIRST)   /* (the first of 47.. built: a KAWA- or PLAITS-only build's kit) */
#define DRUM_OTHER (DRUM_SMASK ? DRUM_SFIRST : FELUCCA_DRUM_SYNTH ? DRUM_SAMPLED : DRUM_X0X ? DRUM_XFIRST : DRUM_XKFIRST)   /* a kit not built: this */
static FASTI(seq) int drum_kit_built(uint32_t k)
{
    if (k < DRUM_SAMPLED)
        return (DRUM_SMASK >> k) & 1;
    if (k < DRUM_SYNTH_END)
        return FELUCCA_DRUM_SYNTH;
#if DS_NXKITS
    if (k >= DRUM_UID_XKIT)
        return k < DRUM_KITS && DS_XKIT_BUILT[k - DRUM_UID_XKIT];
#endif
    k = DRUM_UID_XMACH(k);                         /* (a style kit: its machine's) */
    return k == DRUM_UID_X909 ? FELUCCA_DRUM_X909 : k == DRUM_UID_X808 && FELUCCA_DRUM_X808;
}
static __attribute__((noinline)) uint32_t drum_kit_of(int32_t v)   /* (one copy: the X0X stand-ins) */
{
    uint32_t k = (uint32_t)clamp(v, 0, DRUM_KITS - 1);
#if DS_NXKITS
    if (k >= DRUM_UID_XKIT && !drum_kit_built(k))      /* an extra synthesised kit not built: its stand-in, else another */
        return FELUCCA_DRUM_SYNTH ? DRUM_SAMPLED + DS_XKIT_STANDIN[k - DRUM_UID_XKIT] : DRUM_OTHER;
#endif
    /* an X0X kit not built: the synthesised 909 / 808 (37 -> 6, 38 -> 5; a style kit: its machine's), else sampled */
    if (DRUM_IS_X0X(k) && !drum_kit_built(k))
        k = FELUCCA_DRUM_SYNTH ? DRUM_UID_X909 + DRUM_SAMPLED + 1u - DRUM_UID_XMACH(k) : DRUM_OTHER;
    if ((DRUM_SMASK == 31 && FELUCCA_DRUM_SYNTH) || drum_kit_built(k))   /* (every other kit built: as before) */
        return k;
    return k < DRUM_SAMPLED && FELUCCA_DRUM_SYNTH ? DRUM_SAMPLED : DRUM_OTHER;
}
static FASTI(seq) uint32_t drum_kit(void) { return FAST_CALL(seqev, drum_kit_of)(TDRUM->p[P_E0]); }
#define DRUM_DEFAULT_KIT (FELUCCA_DRUM_SYNTH ? DRUM_SAMPLED : DRUM_SMASK ? DRUM_SFIRST : DRUM_X0X ? DRUM_XFIRST : \
                          DRUM_XKFIRST)   /* power-on: 808; without the 32 kits, the first kit built */

static struct {
    voice_t v[NDRUM];
    uint32_t age;
    int32_t tail;                /* declick: the last output of cut voices, decaying */
    int32_t peak;                /* largest |output| since the UI last looked (TRACKS meter) */
    uint8_t kit[NDRUM];
    int32_t filter[NDRUM], env[NDRUM];
    uint8_t synth[NDRUM];        /* the voice plays a synthesised kit (ds[]) */
    uint8_t lane[NDRUM];         /* the lane that hit it (DRUM_LANES: the click): its mix, sends, inserts, meter */
    dsv_t ds[NDRUM];
    volatile uint16_t hits;      /* bit per lane hit since the UI last looked (pads, key LEDs) */
    volatile uint8_t kick;       /* a kick was hit (fx.c DUCK) */
    int32_t a0, a1;              /* the drum track's mute / solo attenuation over this block (fx.c), Q15, 0 = heard */
} drums;                         /* (no initialiser: .bss, not 1.8 KB of .data copied from flash) */
static int16_t drums_set = -2;   /* SMP_SETS index of "PERC" (GM map), -1 = none, -2 = not looked up yet */

static int32_t ds_buf[CTL];

static FASTI(seqev) int32_t drum_set(void)        /* (kb_raw's too: SEQ_RAM 1's events_block) */
{
    uint32_t i;
    if (drums_set == -2) {
        drums_set = -1;
        for (i = 0; i < SMP_NSETS; i++)
            if (FAST_CALL(seqev, str_eq)(SMP_SETS[i].name, "PERC") && SMP_SETS[i].nz)   /* (a set left out: nz 0) */
                drums_set = (int16_t)i;
    }
    return drums_set;
}

/* ------------------------------------------------------------ lanes --- */
/* The drum track's DRUM_LANES (10) lanes: each plays an instrument the user picks (drum_edit.c dl.inst, SOUND's
 * INSTRUMENT row), and is named after it. An instrument is a GM note (the sampled kits: their samples; the
 * synthesised kits: drum_synth.c DS_MAP; the X0X kits: X9_NOTE / X8_NOTE). INST_* keep the order of the 16 fixed
 * lanes before 2026-10-16 (the tables keyed by them, drum_x0x.c X0X_STYLE, read the instrument), then MID TOM, CLAVE.
 * The Optimist UI: black key n (F#3 .. D#5) selects and plays lane n, F#5 the ACCENT lane; the white keys are steps */
enum { INST_KICK, INST_KICK2, INST_SNARE, INST_CLAP, INST_CH, INST_OH, INST_PH, INST_RIM, INST_SNARE2, INST_LT, INST_HT,
       INST_CRASH, INST_RIDE, INST_SHAKER, INST_CONGA, INST_COWBELL, INST_MT, INST_CLAVE, INST_N };
static const uint8_t INST_NOTE[INST_N] = {36, 35, 38, 39, 42, 46, 44, 37, 40, 43, 48, 49, 51, 70, 63, 56, 47, 75};
static const char *const INST_NAME[INST_N] = {
    "KICK", "KICK 2", "SNARE", "CLAP", "CLOSED HAT", "OPEN HAT", "PEDAL HAT", "RIM",
    "SNARE 2", "LOW TOM", "HI TOM", "CRASH", "RIDE", "SHAKER", "CONGA", "COWBELL", "MID TOM", "CLAVE"};
static const char *const INST_SHORT[INST_N] = {           /* 5 characters: tiles, dials */
    "kick", "kick2", "snare", "clap", "c.hat", "o.hat", "p.hat", "rim",
    "snr 2", "tom l", "tom h", "crash", "ride", "shake", "conga", "bell", "tom m", "clave"};
static const char *const INST_CODE[INST_N] = {     /* 2 characters: the mixer's rows, the drum grids' lanes */
    "BD", "B2", "SD", "CP", "CH", "OH", "PH", "RS", "S2", "LT", "HT", "CR", "RD", "SH", "CG", "CB", "MT", "CL"};
/* the families (the GM notes no lane plays go to a lane of the same family): kick, snare / clap / rim, hats, toms,
 * cymbals, percussion */
static const uint8_t INST_FAM[INST_N] = {0, 0, 1, 1, 2, 2, 2, 1, 1, 3, 3, 4, 4, 5, 5, 5, 3, 5};
/* a fresh project's lanes (dl.inst 0: the lane's default) */
static const uint8_t LANE_DEF_INST[DRUM_LANES] = {INST_KICK, INST_SNARE, INST_CLAP, INST_CH, INST_OH,
                                                  INST_LT, INST_HT, INST_RIM, INST_CRASH, INST_RIDE};
static uint32_t lane_inst(uint32_t l);                 /* drum_edit.c: lane l's instrument (INST_*) */
#define LANE_NOTE_OF(l) (INST_NOTE[lane_inst(l)])
#define LANE_NAME_OF(l) (INST_NAME[lane_inst(l)])
#define LANE_SHORT_OF(l) (INST_SHORT[lane_inst(l)])
#define LANE_CODE_OF(l) (INST_CODE[lane_inst(l)])
/* the ACCENT lane's names (core.h DRUM_ACC: the last lane, no sound) */
#define DACC_NAME "ACCENT"
#define DACC_SHORT "accent"
#define DACC_CODE "AC"
/* the engine's drum notes: the sequencer and the keys hit a lane (DNOTE_LANE | lane: drum_on plays the lane's
 * instrument, each lane its own sound, two lanes on one instrument too); a plain GM note (MIDI in) finds its lane */
#define DNOTE_LANE 0x80u
#define DLANE_NOTE(l) (DNOTE_LANE | (uint32_t)(l))
#define DLANE_NONE 0xFFu                               /* lane_of_note: no lane for the note */
/* a lane code (DLANE_NOTE: drums.lane[], drum_x0x.c xc.lane give a voice's) -> the lane (DRUM_LANES: the click's wood
 * block, or a plain note) */
AINL uint32_t dnote_lane(uint32_t n)
{
    uint32_t l = n & 0x7Fu;
    return (n & DNOTE_LANE) && l < DRUM_LANES ? l : DRUM_LANES;
}
/* a GM note (MIDI in, old projects) -> the instrument it is nearest (35..81; below: kick, above: shaker) */
static const uint8_t INST_OF_GM[81 - 35 + 1] = {
    /* 35 */ 1, 0, 7, 2, 3, 8, 9, 4, 9, 6,
    /* 45 */ 9, 5, 16, 10, 11, 10, 12, 11, 12, 13,
    /* 55 */ 11, 15, 11, 13, 12, 14, 14, 14, 14, 14,
    /* 65 */ 14, 14, 15, 15, 13, 13, 15, 15, 13, 13,
    /* 75 */ 17, 7, 7, 14, 14, 15, 15};
static uint32_t inst_of_gm(uint32_t note) { return note < 35u ? INST_KICK : note > 81u ? INST_SHAKER : INST_OF_GM[note - 35u]; }
/* a GM note -> its lane: the lane on that note, else on its instrument, else on its family (the lowest lane wins),
 * else DLANE_NONE */
static uint32_t lane_of_note(uint32_t note)
{
    uint32_t l, in = inst_of_gm(note);
    for (l = 0; l < DRUM_LANES; l++)
        if (LANE_NOTE_OF(l) == note)
            return l;
    for (l = 0; l < DRUM_LANES; l++)
        if (lane_inst(l) == in)
            return l;
    for (l = 0; l < DRUM_LANES; l++)
        if (INST_FAM[lane_inst(l)] == INST_FAM[in])
            return l;
    return DLANE_NONE;
}
/* the lane of key k (0 = F3 .. 26 = G5), DLANE_NONE: none. The Optimist UI: the black keys in order (F#3 .. D#5:
 * lanes 0..9; F#5, DACC_KEY: seq.c kb_drum_lane, the ACCENT lane); SLOOP's UI: the white keys in order, a black key
 * the white key left of it */
static uint32_t lane_of_key(uint32_t k)
{
    static const int8_t W[12] = {0, -1, 1, -1, 2, -1, 3, 4, -1, 5, -1, 6};   /* from F */
    int32_t i = W[k % 12u];
    static const int8_t B[12] = {-1, 0, -1, 1, -1, 2, -1, -1, 3, -1, 4, -1};   /* from F: F# G# A# C# D# */
    i = B[k % 12u];
    if (i < 0)
        return DLANE_NONE;
    i += (int32_t)(k / 12u) * 5;
    (void)W;
    return (uint32_t)i < DRUM_LANES ? (uint32_t)i : DLANE_NONE;
}
/* the key of lane l (key index), for the key LEDs: the Optimist UI its black key, SLOOP's its white key */
static uint32_t key_of_lane(uint32_t l)
{
    static const uint8_t K[7] = {0, 2, 4, 6, 7, 9, 11};      /* F G A B C D E */
    static const uint8_t B[5] = {1, 3, 5, 8, 10};           /* F# G# A# C# D# */
#if FELUCCA_DRUM_ACCENT && DACC_KEY_ON
    if (l == DRUM_ACC)
        return DACC_KEY;                                    /* the ACCENT lane: the last upper key, 25 */
#endif
    (void)K;
    return (l / 5u) * 12u + B[l % 5u];
}
/* a lane in the editor's messages (io/editor): 0..15 the lanes, 16 the ACCENT lane (the 16 fixed lanes' numbering) <->
 * the device's (DRUM_ACC 10); a wire lane DRUM_LANES..15: EDL_NONE */
#define EDW_ACC 16u
#define EDL_NONE 0xFEu
static uint32_t edl_in(uint32_t w) { return w == EDW_ACC ? DRUM_ACC : w < DRUM_LANES ? w : w < EDW_ACC ? EDL_NONE : w; }
static uint32_t edl_out(uint32_t l) { return l == DRUM_ACC ? EDW_ACC : l; }
/* the white key of step w (0..15) of a window (the step keys' LEDs) */
static uint32_t white_key(uint32_t w)
{
    static const uint8_t K[7] = {0, 2, 4, 6, 7, 9, 11};      /* F G A B C D E */
    return (w / 7u) * 12u + K[w % 7u];
}

/* drum steps: a lane's bit, level, ratchet. Lane DRUM_ACC (10, the ACCENT lane: core.h) is the step's acc byte (bit 0
 * on, bits 1..2 level, bits 3..4 ratchet); dstep_mask is the lanes' (DRUM_LMASK: the stored bits past them ignored),
 * dstep_lanes every step lane's */
#define DACC_ON 1u
#define DACC_LVL(a) (((uint32_t)(a) >> 1) & 3u)
#define DACC_RAT(a) (((uint32_t)(a) >> 3) & 3u)
static FASTI(seqev) int dstep_has(const dstep_t *s, uint32_t l)
{
    return l == DRUM_ACC ? (int)(s->acc & DACC_ON) : (s->on[(l >> 3) & 1u] >> (l & 7u)) & 1u;
}
static FASTI(seqev) uint32_t dstep_lvl(const dstep_t *s, uint32_t l)
{
    return l == DRUM_ACC ? DACC_LVL(s->acc) : (s->lvl[(l >> 2) & 3u] >> ((l & 3u) * 2u)) & 3u;
}
static FASTI(seqev) uint32_t dstep_rat(const dstep_t *s, uint32_t l)
{
    return l == DRUM_ACC ? DACC_RAT(s->acc) : (s->rat[(l >> 2) & 3u] >> ((l & 3u) * 2u)) & 3u;
}
static FASTI(seqev) FAST_OOL(seqev) uint32_t dstep_mask(const dstep_t *s) { return ((uint32_t)s->on[0] | (uint32_t)s->on[1] << 8) & DRUM_LMASK; }
static uint32_t dstep_lanes(const dstep_t *s) { return dstep_mask(s) | (uint32_t)(s->acc & DACC_ON) << DRUM_ACC; }
static void dstep_set(dstep_t *s, uint32_t l, uint32_t lvl, uint32_t rat)   /* lane on, with its level and ratchet */
{
    uint32_t sh = (l & 3u) * 2u, b = (l >> 2) & 3u;
    if (l > DRUM_ACC)
        return;                                     /* (no lane: lane_of_note's DLANE_NONE) */
    if (l == DRUM_ACC) {
        s->acc = (uint8_t)(DACC_ON | (lvl & 3u) << 1 | (rat & 3u) << 3);
        return;
    }
    s->on[(l >> 3) & 1u] |= (uint8_t)(1u << (l & 7u));
    s->lvl[b] = (uint8_t)((s->lvl[b] & ~(3u << sh)) | (lvl & 3u) << sh);
    s->rat[b] = (uint8_t)((s->rat[b] & ~(3u << sh)) | (rat & 3u) << sh);
}
static void dstep_clr(dstep_t *s, uint32_t l)                                /* lane off */
{
    uint32_t sh = (l & 3u) * 2u, b = (l >> 2) & 3u;
    if (l > DRUM_ACC)
        return;
    if (l == DRUM_ACC) {
        s->acc = 0;
        return;
    }
    s->on[(l >> 3) & 1u] &= (uint8_t)~(1u << (l & 7u));
    s->lvl[b] &= (uint8_t)~(3u << sh);
    s->rat[b] &= (uint8_t)~(3u << sh);
}
/* the ACCENT lane (FELUCCA_DRUM_ACCENT): velocity vel of a hit of a step whose accent byte is acc, the drum track's
 * ACCENT amount amt (0..DACC_MAX) added, scaled by the accent step's own level as a hit's velocity is (lvl_vel:
 * NORM x1, GHOST x0.42, SOFT x0.72, HARD x1.27; Q7), at most 127. No accent, amount 0: vel as it was (the ISR: no
 * division) */
static FASTI(seqev) uint32_t dacc_vel(uint32_t vel, uint32_t acc, int32_t amt)
{
    static const uint8_t F[4] = {128, 54, 92, 163};
    uint32_t a;
    if (!(acc & DACC_ON) || amt <= 0)
        return vel;
    a = vel + (((uint32_t)(amt > DACC_MAX ? DACC_MAX : amt) * F[DACC_LVL(acc)]) >> 7);
    return a > 127u ? 127u : a;
}

/* the velocity of a level: as played (LV_NORM: vel), ghost, soft, hard */
static FAST_OOL(seqev) uint32_t lvl_vel(uint32_t lvl, uint32_t vel)
{
    static const uint8_t V[4] = {0, 42, 72, 127};
    return lvl & 3u ? V[lvl & 3u] : vel;
}
/* a MIDI velocity -> the level it records as (keys play 100: LV_NORM) */
static uint32_t vel_lvl(uint32_t vel)
{
    return vel < 56u ? LV_GHOST : vel < 88u ? LV_SOFT : vel < 116u ? LV_NORM : LV_HARD;
}

/* every drum voice stops now, faded by the declick tail (MIDI All Sound Off) */
#if DRUM_X0X
static void x0x_all_off(void);                  /* drum_x0x.c */
#endif
static void drums_off(void)
{
    uint32_t i;
#if DRUM_X0X
    x0x_all_off();
#endif
    for (i = 0; i < NDRUM; i++)
        if (drums.v[i].active) {
            drums.v[i].active = 0;
            drums.tail += drums.v[i].s[7];
        }
}

#if FELUCCA_SD_LANES
/* a drum voice on a card sample (lane_card.c), and its stream given back (the voice ended or taken for another hit) */
AINL int dlc_is(const voice_t *v) { return (uint32_t)(v->s[4] & 0xFF000000) == SMP_STREAM; }
AINL void dlc_let_go(voice_t *v)
{
    uint32_t k = (uint32_t)v->s[4] & 0xFFu;
    if (dlc_is(v) && k < SST_N && sst[k].owner == &v->active)
        sst_stop(k);
}
#endif
/* a voice for a hit: free, else the oldest (stolen: its last value fades, the declick tail); a closed or
 * pedal hat chokes the open one */
static FAST(seq) voice_t *drum_voice(uint32_t note, uint32_t vel, uint32_t lane)
{
    voice_t *v = &drums.v[0];
    uint32_t i;
    if (note == 42u || note == 44u)                 /* hi-hat choke */
        for (i = 0; i < NDRUM; i++)
            if (drums.v[i].active && drums.v[i].note == 46u) {
                drums.v[i].active = 0;
                drums.tail += drums.v[i].s[7];          /* fade what it was playing, not a step */
            }
    for (i = 0; i < NDRUM; i++) {                   /* free voice, else the oldest */
        if (!drums.v[i].active) {
            v = &drums.v[i];
            break;
        }
        if (drums.v[i].age < v->age)
            v = &drums.v[i];
    }
    if (v->active)
        drums.tail += v->s[7];                      /* stolen voice: fade its last value */
#if FELUCCA_SD_LANES
    dlc_let_go(v);                                  /* (a card hit's stream back: lane_card.c) */
#endif
    v->note = (uint8_t)note;
    drums.lane[v - drums.v] = (uint8_t)(lane < DRUM_LANES ? lane : DRUM_LANES);
    v->vel = (uint8_t)vel;
    v->active = 1;
    v->ofs = ev_ofs;                                /* a sequenced hit inside the block: from its sample */
    v->s[7] = 0;
    v->age = ++drums.age;
    return v;
}

/* where the drum voices of a block mix (drums_mix): one sink for the whole drum track (drums_render: the buses
 * themselves), or one a half when the voices are split over the two cores by lane (drum_halves.c: half A onto the
 * buses, half B into its own buffers, added at the join). Every buffer a voice writes or uses as scratch is its sink's,
 * so two halves on two cores share none; what a half adds to the declick tail, its peak and its times are its own too,
 * folded in after (drums_fold) */
typedef struct {
    int32_t *ml, *mr, *rev, *mono;               /* the dry mix L R and the reverb send, or the SLICER's mono (mono != 0) */
    int32_t *sr, *sd, *sc;                       /* the sends REV DLY CHO (sr: rev's bus, the inserts' and the pre sends) */
    int32_t *buf;                                /* a voice's block (DSEND_KEEP: its delay / chorus sends, its inserts) */
    int32_t *dsb;                                /* a synthesised voice's render */
    int32_t *cap;                                /* the drum stem (USB audio): word i * cs */
    uint32_t cs;
    int32_t tail;                                /* the last values of the voices it ended or cut (drums.tail, after) */
    int32_t pk;                                  /* its largest |output| (drums.peak, after) */
    uint32_t prof[3];                            /* drums_prof's ticks of this block: loops, inserts, sends */
} dsink_t;
#define DCAP(H, i) ((H)->cap[(i) * (H)->cs])
#include "drum_edit.c"        /* the lanes' own sounds: edits, user samples, other kits' sounds */
#include "drum_sends.c"       /* the lanes' REV / DLY / CHO sends */
#include "drum_mix.c"         /* the lanes' PAN, MUTE, SOLO and peak meters */
#if DRUM_X0X
#include "x0x/drum_x0x.c"         /* the X0X 909 / 808 kits */
#endif

#if DINS
/* each sound's inserts (fx.c, after: dins_*): the voice's block after its loop, then its pan, mix and sends */
typedef struct {
    int32_t *ml, *mr, *rev, *mono;
    dsink_t *h;                                  /* the half's sink: its block (buf), its sends, its stem */
    int32_t gl0, gld, gr0, grd;                 /* the pan gains at the block's start and their change over it */
    int32_t r, d, c, pre, on;                    /* the voice's sends; pre: the reverb send before the SLICER; FX on */
} dins_mix_t;
static uint32_t dins_of(uint32_t k, uint32_t note, int32_t on);
static void dins_post(uint32_t k, uint32_t note, uint32_t i0, uint32_t i1, uint32_t n, const dins_mix_t *x);
static void dins_restart(uint32_t k);
#endif
#if FELUCCA_SD_LANES
#include "lane_card.c"         /* a lane on a sample of the SD card, streamed */
#endif

static void drum_on(uint32_t note, uint32_t vel)
{
    int32_t si = drum_set(), shift;
    const smp_set_t *set;
    voice_t *v;
    uint32_t i, vi, zi = 0xFFFFu, kit = drum_kit(), lane;
    if (note & DNOTE_LANE) {                        /* a lane's hit: its instrument */
        lane = note & 0x7Fu;
        if (lane >= DRUM_LANES)
            return;
        note = LANE_NOTE_OF(lane);
    } else if (note == 76u || note == 77u || (lane = FAST_CALL(seqev, lane_of_note)(note)) >= DRUM_LANES) {
        lane = DRUM_LANES;                          /* (the click's wood block; a GM note no lane is near: the kit's sound for
                                                     * it, no lane's edits, mix or sends, as the click) */
    }
    if (!((dlm_heard >> lane) & 1u))
        return;                                     /* a muted lane, or another one soloed (drum_mix.c) */
    if (lane < DRUM_LANES)                        /* the pads and key LEDs (not the click's wood block) */
        drums.hits |= (uint16_t)(1u << lane);
    if (note == 35u || note == 36u)
        drums.kick = 1;                             /* (DUCK) */
    DL_PLAY_HIT(lane);                              /* (its automation and LFO for this hit: drum_edit.c dl_ofs_play) */
#if DL_ANY
    kit = dl_kit_of(lane, kit);                     /* (the lane may play another kit's sound, a user sample) */
#if FELUCCA_SD_LANES
    if (lane < DRUM_LANES && dl.src[lane] == DL_CARD) {
        FAST_CALL(seqev, dlc_hit)(lane, note, vel);  /* (the card's stream: flash code, sst_start) */
        return;
    }
#endif
#if FELUCCA_DRUM_USR
    if ((i = dl_usr_of(lane)) != 0u) {
        dl_usr_hit(lane, i, note, vel);
        return;
    }
#endif
#endif
#if DRUM_X0X
    if (DRUM_IS_X0X(kit)) {                         /* an X0X kit (built: drum_kit_of) */
        if (x0x_on(kit, note, vel, lane))
            return;
        kit = x0x_standin(kit);                     /* a sound the machine lacks */
        if (kit >= DRUM_KITS)
            return;                                 /* (nothing else built: silent) */
    }
#endif
    if (DRUM_DS && kit >= DRUM_SAMPLED) {           /* synthesised kit (the 32, KAWA, PLAITS) */
        v = drum_voice(note, vel, lane);
        vi = (uint32_t)(v - drums.v);
#if DINS
        dins_restart(vi);                           /* (its inserts start clean, as its envelope) */
#endif
        drums.synth[vi] = 1;
        drums.kit[vi] = (uint8_t)kit;
        dl_ds_on(&drums.ds[vi], vi, ds_kit(kit), note, vel, lane);
        return;
    }
#if KITS_CARD
    if (kit < DRUM_SAMPLED) {                       /* a sampled kit: its sound on the card (SD card mode: kit_card.c) */
        FAST_CALL(seqev, kc_hit)(lane, note, vel, kit);
        return;
    }
#endif
    if (si < 0)
        return;
    set = &SMP_SETS[si];
    for (i = 0; i < set->nz; i++)
        if (note >= SMP_ZONES[set->z0 + i].lo && note <= SMP_ZONES[set->z0 + i].hi)
            zi = set->z0 + i;
    if (zi == 0xFFFFu)
        return;
    v = drum_voice(note, vel, lane);
    vi = (uint32_t)(v - drums.v);
#if DINS
    dins_restart(vi);
#endif
    v->s[4] = (int32_t)zi;
    v->ph[0] = v->ph[1] = 0;
    v->ph[2] = ~0u;                                 /* (no end before the sample's) */
    v->s[0] = v->s[1] = v->s[2] = 0;
    v->s[3] = FAR(sample_next)(&SMP_ZONES[zi], v, 0);  /* (a hit: XIP calls the RAM code) */
    shift = kit == 1u ? (note <= 36u ? -5 : -2) : kit == 3u ? 2 : kit == 4u ? -1 : 0;
    shift += dl_tune_play(lane);
    v->s[5] = (int32_t)((pow2_q16((int32_t)note * 16 + shift * 16 - SMP_ZONES[zi].root16) >> 8) * (SMP_ZONES[zi].rate >> 8));
    drums.kit[vi] = (uint8_t)kit;
    drums.synth[vi] = 0;
    drums.filter[vi] = 0;
    drums.env[vi] = 32767;
    dl_smp_fx(vi, lane);
}

/* the drum track's glides (after X0X 0.10.1: fx.c glide_next): its LEVEL (GLO > DRUMS LEVEL) ramps per sample, in
 * the mute / solo fade's ramp; its PAN steps once a block (0.7 ms steps, each < 7 % of the move); nothing sounding,
 * they settle at once. The lanes' sends do not glide (X0X's do not) */
static struct {
    int32_t lv0, lv, pl, pr;                     /* the level this block starts and ends at; the pan gains */
    uint8_t on;                                  /* 0: the next block starts at the targets */
} dgl;
/* one block on (XIP: once a block) to LEVEL lvl, the pan gains gl gr; 0: nothing sounds (settled, nothing to mix) */
static __attribute__((noinline)) int dgl_block(int32_t lvl, int32_t gl, int32_t gr)
{
    uint32_t any = drums.tail != 0, j;
    for (j = 0; j < NDRUM; j++)
        any |= drums.v[j].active;
#if DRUM_X0X
    any |= x0x_sounding() != 0;                 /* (the X0X channels: not drums.v voices) */
#endif
    if (!any || !dgl.on) {                      /* nothing sounds (or the first block): at the targets */
        dgl.on = (uint8_t)any;
        dgl.lv = lvl, dgl.pl = gl, dgl.pr = gr;
    }
    dgl.lv0 = dgl.lv;
    dgl.lv = glide_next(dgl.lv, lvl), dgl.pl = glide_next(dgl.pl, gl), dgl.pr = glide_next(dgl.pr, gr);
    return any != 0;
}

/* the drum track's LEVEL (G_DRLVL 0..127) -> its gain, Q15 (up to 2.0 at 127). 0..100 linear as ever (v * 200: 100 =
 * -4.3 dB, a saved project's level unchanged); above 100 on to +6 dB at 127, LEVEL_Q12's half-dB steps
 * interpolated (index 103.4 + 0.76 a step): it was -2.2 dB at the top, synth tracks reach +7.5 dB (op_cells.c too) */
AINL int32_t drlvl_q15(int32_t v)
{
    int32_t x, i, f;
    if (v <= 100)
        return v * 200;
    x = 103 * 256 + 102 + (v - 100) * 195;          /* the index, Q8 (127: 123.97 = +6.0 dB) */
    i = x >> 8, f = x & 255;
    return (int32_t)LEVEL_Q12[i] * 8 + (((int32_t)(LEVEL_Q12[i + 1] - LEVEL_Q12[i]) * 8 * f) >> 8);
}

/* adds the drums into the dry mix and the reverb send; mono != 0: into mono instead, before the
 * pan and the send (the SLICER, slicer.c slicer_drums, does those after it) */
static uint32_t drums_prof[4];                  /* ticks x 8, smoothed over ~8 blocks (as dual_cost): the sampled voices' loops, their
                                                 * inserts (dins_post), their sends (dsend_post), the X0X voices; the console's cpu1 */
#ifdef OPT_DRUMS_PROF                           /* (fm1-base's port, opt_core.c: the counters read by its console's cpu1) */
#ifdef PLAT_HOST
#define DPROF_T() fm1_ticks()
#else
#define DPROF_T() FAR(plat_ticks24)()           /* (RAM code: a call through a pointer, as opt_dual.c's dual_ticks) */
#endif
#else
#define DPROF_T() 0u                            /* (the classic build, the host's generators: no clock, the counters stay 0) */
#endif
#define DPROF(k, t0) do { uint32_t t_ = DPROF_T() - (t0); drums_prof[k] += t_ - (drums_prof[k] >> 3); } while (0)
/* the block's values every voice reads, worked out once before them (drums_pre): both halves read them, neither writes */
static struct {
    int32_t on, lvl, pre;                        /* the drums' FX on; LEVEL (Q15); the SLICER on, the lanes not alike */
    int32_t gl, gr, ga, gb;                      /* the pan gains; level x mute at the block's start and end */
} dblk;
/* before the voices (CPU0, before the fork when they are split): the lanes' send levels, the glides, the gains;
 * 0: nothing sounds (no voice, no tail: nothing to mix) */
static HOT int drums_pre(int32_t mono)
{
    int32_t gl, gr;
    dblk.on = fx_on(TDRUM), dblk.lvl = drlvl_q15(song.g[G_DRLVL]);   /* (core.h: up to 2.0) */
    FAR(dsend_table)(dblk.on);                      /* the lanes' send levels this block (drum_sends.c) */
    dblk.pre = mono && FAR(dsend_one)(dblk.on) < 0; /* the SLICER on, the lanes not alike: sends before it */
    pan_gains(trk[TRK_DRUM].p[P_PAN], &gl, &gr);    /* (dsp.c) */
    if (!FAR(dgl_block)(dblk.lvl, gl, gr))
        return 0;
    dblk.gl = dgl.pl, dblk.gr = dgl.pr;
#if FELUCCA_USB_AUDIO && FELUCCA_USB_AUDIO_8
    for (uint32_t l = 0; l < DRUM_LANES; l++)       /* (each lane's pan, for its stereo USB tap: ua_mx.h) */
        if (dlt_live >> l & 1u) {
            int32_t z0 = 0, z1 = 0;
            ua_lane_g[l][0] = dblk.gl, ua_lane_g[l][1] = dblk.gr;
            dlm_gains(l, &ua_lane_g[l][0], &z0, &ua_lane_g[l][1], &z1);
        }
#endif
    dblk.ga = mulq15(dgl.lv0, 32767 - drums.a0), dblk.gb = mulq15(dgl.lv, 32767 - drums.a1);   /* level x mute, over the block */
    return 1;
}
/* the declick tail (~0.4 ms) of the voices cut before this block, into H: before the voices add to it (drums_fold) */
static HOT void drums_tail(const dsink_t *H, uint32_t n)
{
    uint32_t i;
    int32_t *ml = H->ml, *mr = H->mr, *mono = H->mono;
    for (i = 0; i < n && drums.tail; i++) {
        if (mono) {
            mono[i] += drums.tail;
        } else {
            ml[i] += drums.tail;
            mr[i] += drums.tail;
#if FELUCCA_USB_AUDIO
            DCAP(H, i) += drums.tail;
#endif
        }
        drums.tail -= drums.tail / 16 + (drums.tail > 0 ? 1 : drums.tail < 0 ? -1 : 0);
    }
}
/* the voices whose lane is in lm (bit l: lane l; bit DRUM_LANES: the click's and plain notes'), and the X0X channels
 * when x0x, into H. Per-voice state (drums.v[k], dv, the inserts' dins_st[k], filter[k], env[k]) and per-lane state
 * (the meters, the USB lane taps) are touched only for those: two calls with disjoint lanes may run at once, one a core
 * (drum_halves.c). A voice's samples are the same whichever call renders it; the buses are integer sums */
static HOT __attribute__((noinline)) void drums_mix(dsink_t *H, uint32_t lm, int x0x, uint32_t n)   /* (tests/target_budget.py measures it) */
{
    uint32_t k, i;
    int32_t *ml = H->ml, *mr = H->mr, *rev = H->rev, *mono = H->mono, *kb = H->buf;   /* (in locals: a store into the mix
                                                     * reads H again otherwise) */
    int32_t on = dblk.on, lvl = dblk.lvl, pre = dblk.pre, pk = 0, tl = 0;
    int32_t gl = dblk.gl, gr = dblk.gr, ga = dblk.ga, gb = dblk.gb;
#if DINS
    dins_mix_t dx;
    dx.ml = ml, dx.mr = mr, dx.rev = rev, dx.mono = mono, dx.h = H, dx.pre = pre, dx.on = on;
    dx.gl0 = gl, dx.gld = 0, dx.gr0 = gr, dx.grd = 0;
#endif
    (void)lvl, (void)x0x;
    for (k = 0; k < NDRUM; k++) {               /* synthesised voices: render, then as below */
        voice_t *v = &drums.v[k];
        uint32_t m = n < CTL ? n : CTL, o;          /* (the mix runs in blocks of CTL) */
        int32_t r, d, c;                            /* its lane's sends (drum_sends.c) */
        uint32_t ln = drums.lane[k];            /* its lane: heard, its pan, its meter (drum_mix.c) */
        if (!((lm >> ln) & 1u))
            continue;                               /* (the other half's lane: its voice not even read, drum_halves.c) */
        if (!v->active || !drums.synth[k])
            continue;
        int32_t vpk = 0, *db = H->dsb;
        if (!((dlm_heard >> ln) & 1u)) {            /* muted meanwhile: it stops, declicked */
            v->active = 0;
            tl += v->s[7];
            v->s[7] = 0;
            continue;
        }
        int32_t pl0 = gl, pld = 0, pr0 = gr, prd = 0;
        dsend_of(DLANE_NOTE(drums.lane[k]), &r, &d, &c);
        dlm_gains(ln, &pl0, &pld, &pr0, &prd);
#if DINS
        uint32_t ins = dins_of(k, DLANE_NOTE(drums.lane[k]), on);     /* its inserts run: mixed after its loop (dins_post) */
#endif
        o = v->ofs < m ? v->ofs : 0u;               /* a hit inside the block: from its sample */
        v->ofs = 0;
        if (!ds_render(&drums.ds[k], db + o, m - o))
            v->active = 0;
        for (i = o; i < m; i++) {
            int32_t s = (int32_t)(((int64_t)db[i] * (ga + (((gb - ga) * (int32_t)i) >> CTL_LOG2))) >> 15);   /* (64 bits: LEVEL > 1.0) */
#if FELUCCA_DRUM_EDIT
            if (dv.on[k])                              /* the lane's CUT - */
                s = dl_smp_apply(k, s, v);
#endif
            v->s[7] = s;
            kb[i] = s;                              /* (DSEND_KEEP: its delay / chorus sends, after its loop) */
            if (s > vpk || -s > vpk)
                vpk = s < 0 ? -s : s;
#if DINS
            if (ins)
                continue;                           /* (its inserts first: dins_post mixes it) */
#endif
            if (mono) {
                mono[i] += s;
                continue;
            }
            ml[i] += (s * pl0) >> 12;
            mr[i] += (s * pr0) >> 12;
#if FELUCCA_USB_AUDIO
            DCAP(H, i) += s;
#endif
            if (r)
                rev[i] += mulq15(s, r);
        }
        dlm_peak(ln, vpk);
        if (vpk > pk)
            pk = vpk;
#if FELUCCA_USB_AUDIO
#if DINS
        if (!ins)                                   /* (with inserts: dins_post taps their output) */
#endif
            dlt_add(ln, kb, o, m);                  /* its lane's USB tap, when a channel takes it (ua_tap.h) */
#endif
#if DINS
        if (ins) {
            dx.r = r, dx.d = d, dx.c = c, dx.gl0 = pl0, dx.gld = pld, dx.gr0 = pr0, dx.grd = prd;
            dins_post(k, DLANE_NOTE(drums.lane[k]), o, m, m, &dx);
        } else
#endif
        DSEND_POST(H, o, m, r, d, c, pre);
        if (!v->active) {
            tl += v->s[7];                          /* ended: no step at the end */
            v->s[7] = 0;
        }
    }
    uint32_t tp = DPROF_T(), tp_loop = 0, tp_ins = 0, tp_snd = 0, tq;   /* (drums_prof: the sampled voices) */
    for (k = 0; k < NDRUM; k++) {
        voice_t *v = &drums.v[k];
        uint32_t ln = drums.lane[k];            /* its lane: heard, its pan, its meter (drum_mix.c) */
        if (!((lm >> ln) & 1u) || drums.synth[k])
            continue;                               /* (the other half's lane: its voice not even read, drum_halves.c) */
        const smp_zone_t *z = smp_zone((uint32_t)v->s[4]);   /* (a user sample on a lane: its slot) */
        uint32_t frac = v->ph[1], stepq = (uint32_t)v->s[5], i0;   /* Q16 source samples per output (drum_on) */
        int32_t g, r, d, c;
        if (!v->active)
            continue;
        int32_t vpk = 0;
        if (!((dlm_heard >> ln) & 1u)) {            /* muted meanwhile: it stops, declicked */
            v->active = 0;
            tl += v->s[7];
            v->s[7] = 0;
            continue;
        }
        int32_t g1, dg, pl0 = gl, pld = 0, pr0 = gr, prd = 0;
        dsend_of(DLANE_NOTE(drums.lane[k]), &r, &d, &c);
        g = mulq15(mulq15(dgl.lv0, v->vel * 258), 32767 - drums.a0);   /* x mute, over the block (before the x1.75: */
        g1 = mulq15(mulq15(dgl.lv, v->vel * 258), 32767 - drums.a1);   /* LEVEL up to 2.0, no 32-bit overflow) */
        g += g * 3 >> 2;                           /* x1.75 (+5 dB): as loud as the synthesised kits */
        g1 += g1 * 3 >> 2;
        dg = g1 - g;
        dlm_gains(ln, &pl0, &pld, &pr0, &prd);
#if DINS
        uint32_t ins = dins_of(k, DLANE_NOTE(drums.lane[k]), on);
#endif
        i = v->ofs < n ? v->ofs : 0u;              /* a hit inside the block: from its sample */
        v->ofs = 0;
        i0 = i;
        /* the block's invariants, read once (uint8_t: a char is read again after every store into the mix otherwise) */
        uint32_t kit = drums.kit[k], dvon = FELUCCA_DRUM_EDIT && dv.on[k];
#if FELUCCA_DRUM_EDIT
        dl_smp_t de;
        if (dvon)
            dl_smp_get(k, &de);                     /* (its DECAY, CUT, LEVEL in locals: drum_edit.c) */
#endif
#if FELUCCA_SD_LANES
        dlc_blk_t cb;
        uint32_t card = (uint32_t)dlc_is(v);
        if (card) {
            dlc_open(v, &cb);                       /* (its stream once a block: lane_card.c) */
            cb.tail = &tl;                          /* (its end declicked: this half's tail) */
        }
#endif
        tq = DPROF_T();
        for (; i < n; i++) {
            int32_t s;
            frac += stepq;
            while (frac >= 65536u) {
                frac -= 65536u;
                v->s[2] = v->s[3];
#if FELUCCA_SD_LANES
                if (card) {                         /* a card sample (lane_card.c): its next frame, else it ended */
                    if (!dlc_step(v, &cb))
                        break;
                    continue;
                }
#endif
                if (v->ph[0] >= z->n || v->ph[0] >= v->ph[2]) {   /* (ph[2]: a lane's hit ends there) */
                    v->active = 0;
                    if (v->s[4] >= 0x8000)
                        tl += v->s[7];              /* (cut short: declicked) */
                    break;
                }
                v->s[3] = sample_next(z, v, 0);
            }
            if (!v->active)
                break;
            s = lerp16(v->s[2], v->s[3], frac);         /* (dsp.c) */
            s = (int32_t)(((int64_t)s * (g + ((dg * (int32_t)i) >> CTL_LOG2))) >> 15);   /* (64 bits: g up to ~3.5) */
            if (kit == 1u || kit == 4u) {
                drums.filter[k] += (s - drums.filter[k]) >> (kit == 1u ? 2 : 1);
                s = drums.filter[k];
                if (kit == 4u) s = (s >> 8) * 256;
            } else if (kit == 2u) {
                s = mulq15(s, drums.env[k]);
                drums.env[k] = decay_to0(drums.env[k]);   /* (dsp.c) */
                if (drums.env[k] <= 0) v->active = 0;
            }
#if FELUCCA_DRUM_EDIT
            if (dvon)                              /* the lane's DECAY, CUT, LEVEL */
                s = dl_smp_run(&de, s, v);
#endif
            v->s[7] = s;
            kb[i] = s;                              /* (DSEND_KEEP: its delay / chorus sends, after its loop) */
            if (s > vpk || -s > vpk)
                vpk = s < 0 ? -s : s;
#if DINS
            if (ins)
                continue;                           /* (its inserts first: dins_post mixes it) */
#endif
            if (mono) {
                mono[i] += s;
                continue;
            }
            ml[i] += (s * pl0) >> 12;
            mr[i] += (s * pr0) >> 12;
#if FELUCCA_USB_AUDIO
            DCAP(H, i) += s;
#endif
            if (r)
                rev[i] += mulq15(s, r);
        }
        tp_loop += DPROF_T() - tq;
#if FELUCCA_DRUM_EDIT
        if (dvon)
            dl_smp_put(k, &de);                     /* (its envelope and filter on to the next block) */
#endif
        dlm_peak(ln, vpk);
        if (vpk > pk)
            pk = vpk;
#if FELUCCA_USB_AUDIO
#if DINS
        if (!ins)
#endif
            dlt_add(ln, kb, i0, i);                 /* (i: where it ended) */
#endif
        tq = DPROF_T();
#if DINS
        if (ins) {
            dx.r = r, dx.d = d, dx.c = c, dx.gl0 = pl0, dx.gld = pld, dx.gr0 = pr0, dx.grd = prd;
            dins_post(k, DLANE_NOTE(drums.lane[k]), i0, i, n, &dx);
            tp_ins += DPROF_T() - tq;
        } else
#endif
        {
            DSEND_POST(H, i0, i, r, d, c, pre);    /* (i: where it ended) */
            tp_snd += DPROF_T() - tq;
        }
        v->ph[1] = frac;
    }
    H->prof[0] += tp_loop, H->prof[1] += tp_ins, H->prof[2] += tp_snd;
    H->tail += tl;
    if (x0x) {                                      /* the X0X kits' voices (one call of a block: their shared sum) */
        tp = DPROF_T();
#if DRUM_X0X
        pk = FAR(drums_x0x)(H, n, on, lvl, pre, gl, gr, pk);
#endif
        DPROF(3, tp);
    }
    if (pk > H->pk)
        H->pk = pk;
}
/* after the voices (CPU0, after the join when they are split): what each sink added to the declick tail, its peak,
 * its times (b: 0 for one sink) */
static HOT void drums_fold(const dsink_t *a, const dsink_t *b)
{
    uint32_t k;
    int32_t pk = drums.peak;
    drums.tail += a->tail + (b ? b->tail : 0);
    if (a->pk > pk)
        pk = a->pk;
    if (b && b->pk > pk)
        pk = b->pk;
    drums.peak = pk;
    for (k = 0; k < 3u; k++)
        drums_prof[k] += (a->prof[k] + (b ? b->prof[k] : 0u)) - (drums_prof[k] >> 3);
}
/* a sink onto these buses (ml mr rev, or mono) and the global sends, scratch and stem (the drum track as one job) */
static HOT void dsink_bus(dsink_t *H, int32_t *ml, int32_t *mr, int32_t *rev, int32_t *mono)
{
    H->ml = ml, H->mr = mr, H->rev = rev, H->mono = mono;
    H->sr = send_r, H->sd = send_d, H->sc = send_c;
    H->buf = dsend_buf, H->dsb = ds_buf;
#if FELUCCA_USB_AUDIO
    H->cap = track_capture + TRK_DRUM, H->cs = NTRK;
#else
    H->cap = 0, H->cs = 0;
#endif
    H->tail = 0, H->pk = 0, H->prof[0] = H->prof[1] = H->prof[2] = 0;
}
/* the drum track as one job: every voice, in the order they always ran (synthesised, sampled, X0X) */
static HOT void drums_one(int32_t *ml, int32_t *mr, int32_t *rev, int32_t *mono, uint32_t n)
{
    dsink_t H;
    if (!drums_pre(mono != 0))
        return;
    dsink_bus(&H, ml, mr, rev, mono);
    drums_tail(&H, n);
    drums_mix(&H, ~0u, 1, n);
    drums_fold(&H, 0);
}
static HOT void drums_render(int32_t *ml, int32_t *mr, int32_t *rev, uint32_t n) { drums_one(ml, mr, rev, 0, n); }
static HOT void drums_render_mono(int32_t *mono, uint32_t n) { drums_one(0, 0, 0, mono, n); }
