/* SPDX-License-Identifier: GPL-3.0-only */
/* The unit the Launchpad core drives, at compile time (owner 2026-11-26: the core is shared with the FM-1, "make it ultra compact. on fm1 flash is very pricey"): another
 * unit passes -D flags (or keeps its own copy of this header); the defaults are jank's Digitone II. A build compiles only what its unit has: nothing here is a run-time
 * choice. docs/launchpad.md, "Using the core on another unit". */
#ifndef JANK_LPUNIT_H
#define JANK_LPUNIT_H

/* JLAPP_UNIT_RT 1 (the User 2026-12-04: one Launchpad core on the FM-1 drives EITHER the FM-1 or a Digitone II): what the two units differ in is a run-time choice, each struct jlapp
 * pointing to its unit's struct jlunit (below): the tracks, the Session page (clips or patterns), UNDO, Record held's ring, the chord's size and the scale list. Every unit's code is
 * built; the other switches stay compile time and are the same for both. JLN_TRACKS is then the most tracks a unit has (16), for the arrays. 0 (jank, and the FM-1 alone): one unit,
 * the switches below, the same code as before the switch existed. */
#ifndef JLAPP_UNIT_RT
#define JLAPP_UNIT_RT 0
#endif
#if JLAPP_UNIT_RT && (defined JLAPP_CLIPS || defined JLAPP_UNDO || defined JLAPP_RECHOLD_UNIT || defined JLAPP_CHORD_MAX)
#error "JLAPP_UNIT_RT: JLAPP_CLIPS, JLAPP_UNDO, JLAPP_RECHOLD_UNIT and JLAPP_CHORD_MAX are the unit's (struct jlunit), not switches"
#endif
#if JLAPP_UNIT_RT && !defined JLN_TRACKS
#define JLN_TRACKS 16u
#endif

#ifndef JLN_TRACKS
#define JLN_TRACKS 16u                 /* 1..16: the track pads, the select overlay, the drum quadrant and the mixer show this many; a pad past them is dark and does nothing */
#endif
#if !JLAPP_UNIT_RT
#ifndef JLAPP_CLIPS
#define JLAPP_CLIPS 0                  /* the Session page: 0 the Digitone's 128 patterns (jank_lpsess.[ch]), 1 the unit's clips, per track (jank_lpclips.[ch]) */
#endif
#endif
#if !defined JLCL_TRACKS && JLAPP_UNIT_RT
#define JLCL_TRACKS 4u                 /* (run time: the clips are the FM-1's) */
#endif
#ifndef JLCL_TRACKS
#define JLCL_TRACKS JLN_TRACKS         /* the clips page's track columns, 1..7 (the 8th holds the scenes): the FM-1's 4 (its drum lanes, tracks of their own, share the drum track's clips) */
#endif
#ifndef JLCL_SLOTS
#define JLCL_SLOTS 16u                 /* a track's clip slots (and the scenes): two halves of 8 rows */
#endif
#ifndef JLAPP_RECORD
#define JLAPP_RECORD 1                 /* scene 8 records (JLAPP_ACT_RECORD); 0: dark, does nothing, compiled away */
#endif
#ifndef JLAPP_ERASE
#define JLAPP_ERASE 1                  /* scene 4 held erases (JLAPP_ACT_ERASE); 0: the same */
#endif
#if !JLAPP_UNIT_RT
#ifndef JLAPP_UNDO
#define JLAPP_UNDO 0                   /* scenes 1 and 2 are UNDO and REDO (JLAPP_ACT_UNDO / REDO) in Note and the step modes (the FM-1's own undo: the Digitone has no such command); 0: dark, do nothing, compiled away */
#endif
#endif
#ifndef JLAPP_MUTE
#define JLAPP_MUTE 1                   /* scene 6 is Mute: held, a track pad (Note mode, the drum step mode) or a lane pad toggles that track's / lane's mute (JLAPP_ACT_MUTE, the whole mask); 0: dark, does nothing, compiled away */
#endif
#ifndef JLAPP_SOLO
#define JLAPP_SOLO 1                   /* scene 7 is Solo: a tap toggles the current track's solo (JLAPP_ACT_MUTE, which 1); 0: the same */
#endif
#ifndef JLAPP_GRID
#define JLAPP_GRID 1                   /* scene 3 is GRID SPEED (JLAPP_ACT_GRID: the current track's step division 1/4 1/8 1/16 1/32 in turn; the unit says the current one: jlapp_set_grid); the Digitone has it through GRID SPEED (73, dn2-wishes lpcmd, not tried on hardware): a Digitone without it leaves the button dark (jlapp_set_grid_ok); 0: dark, compiled away */
#endif
#ifndef JLAPP_STEP_MUTE
#define JLAPP_STEP_MUTE 1              /* Mute held + a step pad of the melodic step mode (and a drum lane's) toggles that step's mute (JLAPP_ACT_STEP_MUTE; jdl_step.muted lights it); the Digitone has it through STEP MUTE (75, dn2-wishes lpcmd, not tried on hardware): a Digitone without it says NO STEP MUTE (jlapp_set_step_mute); 0: dark, compiled away */
#endif
#ifndef JLAPP_CHORD_STEP
#define JLAPP_CHORD_STEP 1             /* the melodic step mode's chord gesture (the User 2026-11-29): a step pad held shows the step's notes on the keys (lit) and a key toggles its note in the step's chord (JDL_STEP_ADD / JDL_STEP_REMOVE). 1 on the Digitone with STEP ops 3 / 4 (dn2-wishes lpcmd, not tried on hardware) and, for a Digitone without them, the fallback (a key sets or clears the one note, a step with a chord says NO CHORD EDIT, jlapp_set_chord_add), 1 on the FM-1; 0: compiled away */
#endif
#if !JLAPP_UNIT_RT
#ifndef JLAPP_CHORD_MAX
#define JLAPP_CHORD_MAX 8u             /* the notes a step's chord holds as the core shows and edits them (at most JDL_CHORD_NOTES: the Digitone's 8; the FM-1 builds with 4, its step_t holds 4); CHORD FULL beyond it, the key still sounds */
#endif
#endif
#ifndef JLAPP_RECHOLD
#define JLAPP_RECHOLD 1                /* scene 8 HELD clears the current track as the FM-1 panel's REC held does (the ring, then the clear; a tap still arms); 0: a tap only, compiled away */
#endif
#if !JLAPP_UNIT_RT
#ifndef JLAPP_RECHOLD_UNIT
#define JLAPP_RECHOLD_UNIT 0           /* 1: the unit draws the ring and does the clear itself (JLAPP_ACT_REC_RING, JLAPP_ACT_REC_CLEAR: the FM-1's panel ring, op_input.c); 0: Jank's own, for the Digitone: the progress is a MESSAGE bar and the clear is STEP clears, jank_lpapp.h */
#endif
#endif
#ifndef JLAPP_MSG_MAX
#define JLAPP_MSG_MAX 21u              /* a message, with its NUL: 20 characters (the Digitone's MESSAGE command takes that many); a unit with a screen of its own can allow longer ones */
#endif
#ifndef JLAPP_TXT_DELETE
#define JLAPP_TXT_DELETE "DEL NOTE UNDER HEAD"   /* the Delete button's message (19 characters: fits the Digitone's 20) */
#endif
#ifndef JLX_ONLY_X
#define JLX_ONLY_X 0                   /* 1: the Launchpad X alone (the FM-1): the other models' table, SysEx and code paths (jank_lpx.h) are compiled away */
#endif
#ifndef JLAPP_FIXED_VEL
#define JLAPP_FIXED_VEL 1              /* the scale page's pad 3 switches fixed velocity (and the Mini MK3 / MK2 play fixed); 0: dark, does nothing, compiled away */
#endif
/* The parts and lanes layout (the FM-1, 2026-11-29; a unit turns it on at run time with jlapp_set_lane_layout, default OFF, the Digitone's layout then as ever): the unit's tracks are
 * JLN_PARTS synth parts (tracks 0..JLN_PARTS-1), the drum track as a whole (track JLN_DRUM_TRACK) and the drum track's lanes, each a track of its own from JLN_LANE0 on (JLN_LANES of them). */
#ifndef JLN_PARTS
#define JLN_PARTS 3u
#endif
#ifndef JLN_DRUM_TRACK
#define JLN_DRUM_TRACK 3u
#endif
#ifndef JLN_LANE0
#define JLN_LANE0 4u
#endif
#ifndef JLN_LANES
#define JLN_LANES 10u
#endif
#if JLN_TRACKS < 1 || JLN_TRACKS > 16 || (JLAPP_UNIT_RT && JLN_TRACKS != 16)
#error "JLN_TRACKS: 1..16 (JLAPP_UNIT_RT: 16, the most a unit has)"
#endif
#if JLN_LANE0 + JLN_LANES > 16 || JLN_PARTS > JLN_DRUM_TRACK || JLN_LANES > 12
#error "JLN_PARTS / JLN_DRUM_TRACK / JLN_LANE0 / JLN_LANES: parts before the drum track, its lanes 12 at most, all within 16 tracks"
#endif

/* track t is past the unit's last one: the pads name up to 16 (two rows of 8, the 4x4 quadrant, the mixer's two banks). Constant 0 with 16 tracks. JLN_TRACKS_OF(o): the
 * unit's tracks as a struct jln or jlmx `o` knows them (run time: copied from the unit at init, o->tracks; else the constant), JLN_NO_TRACK_OF the same test with it */
#if JLAPP_UNIT_RT
#define JLN_TRACKS_OF(o) ((unsigned)(o)->tracks)
#else
#define JLN_NO_TRACK(t) (JLN_TRACKS < 16u && (unsigned)(t) >= JLN_TRACKS)
#define JLN_TRACKS_OF(o) JLN_TRACKS
#endif
#define JLN_NO_TRACK_OF(o, t) (JLN_TRACKS_OF(o) < 16u && (unsigned)(t) >= JLN_TRACKS_OF(o))

/* What is built (JLAPP_HAS_*) and what the unit uses (JLU_*(a), a struct jlapp): one unit, the switches; run time, everything built and the unit's descriptor says */
#if JLAPP_UNIT_RT                      /* (constants 0 / 1: they are used in code too) */
#define JLAPP_HAS_CLIPS 1              /* the clips page (jank_lpclips.h) */
#define JLAPP_HAS_DN2 1                /* the Digitone's patterns page (jank_lpsess.h), its transport (jank_lptrans.h), its MIDI clock */
#define JLAPP_HAS_RH_UNIT JLAPP_RECHOLD   /* Record held: the unit's ring and clear */
#define JLAPP_HAS_RH_OWN JLAPP_RECHOLD    /* ... Jank's own (a MESSAGE bar, STEP clears) */
#else
#define JLAPP_HAS_CLIPS (JLAPP_CLIPS != 0)
#define JLAPP_HAS_DN2 (JLAPP_CLIPS == 0)
#define JLAPP_HAS_RH_UNIT (JLAPP_RECHOLD && JLAPP_RECHOLD_UNIT)
#define JLAPP_HAS_RH_OWN (JLAPP_RECHOLD && !JLAPP_RECHOLD_UNIT)
#endif
#if JLAPP_UNIT_RT
#include <stdint.h>
struct jln_scale;
/* a unit's scale list as an object (jank_lpscales.h's contract as data): the list, and the places the scale page's relative pad needs (count: the unit has none) */
struct jls_table {
    const struct jln_scale *(*get)(unsigned i);        /* NULL past the end */
    int (*index_of)(const struct jln_scale *s);        /* its place in the list, -1 if it is not one of them */
    uint8_t count, major, minor, minor_pentatonic, major_pentatonic, melodic_minor, harmonic_minor;
};
/* a unit (the Digitone II: jlunit_dn2, jank_lpscales_dn2.h; the FM-1: Optimist's) */
struct jlunit {
    uint8_t tracks;                    /* 9..16 (two rows of track pads, two mixer banks: JLAPP_TRACK_ROWS, JLMX_BANKS) */
    uint8_t clips;                     /* the Session page: 1 the unit's clips, 0 the Digitone's patterns, with its transport and clock (JLAPP_CLIPS) */
    uint8_t undo;                      /* scenes 1 and 2 are UNDO / REDO (JLAPP_UNDO) */
    uint8_t rechold_unit;              /* Record held: the unit's ring and clear (JLAPP_RECHOLD_UNIT) */
    uint8_t chord_max;                 /* a step's chord, at most JDL_CHORD_NOTES (JLAPP_CHORD_MAX) */
    const struct jls_table *scales;
};
#define JLU_CLIPS(a) ((a)->unit->clips)
#define JLU_UNDO(a) ((a)->unit->undo)
#define JLU_RECHOLD_UNIT(a) ((a)->unit->rechold_unit)
#define JLU_CHORD_MAX(a) ((unsigned)(a)->unit->chord_max)
#else
#define JLU_CLIPS(a) JLAPP_CLIPS
#define JLU_UNDO(a) JLAPP_UNDO
#define JLU_RECHOLD_UNIT(a) JLAPP_RECHOLD_UNIT
#define JLU_CHORD_MAX(a) JLAPP_CHORD_MAX
#endif
#endif
