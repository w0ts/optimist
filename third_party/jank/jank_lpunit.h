/* SPDX-License-Identifier: GPL-3.0-only */
/* The unit the Launchpad core drives, at compile time (owner 2026-11-26: the core is shared with the FM-1, "make it ultra compact. on fm1 flash is very pricey"): another
 * unit passes -D flags (or keeps its own copy of this header); the defaults are jank's Digitone II. A build compiles only what its unit has: nothing here is a run-time
 * choice. docs/launchpad.md, "Using the core on another unit". */
#ifndef JANK_LPUNIT_H
#define JANK_LPUNIT_H

#ifndef JLN_TRACKS
#define JLN_TRACKS 16u                 /* 1..16: the track pads, the select overlay, the drum quadrant and the mixer show this many; a pad past them is dark and does nothing */
#endif
#ifndef JLAPP_CLIPS
#define JLAPP_CLIPS 0                  /* the Session page: 0 the Digitone's 128 patterns (jank_lpsess.[ch]), 1 the unit's clips, per track (jank_lpclips.[ch]) */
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
#ifndef JLAPP_UNDO
#define JLAPP_UNDO 0                   /* scenes 1 and 2 are UNDO and REDO (JLAPP_ACT_UNDO / REDO) in Note and the step modes (the FM-1's own undo: the Digitone has no such command); 0: dark, do nothing, compiled away */
#endif
#ifndef JLAPP_MUTE
#define JLAPP_MUTE 1                   /* scene 6 is Mute: held, a track pad (Note mode, the drum step mode) or a lane pad toggles that track's / lane's mute (JLAPP_ACT_MUTE, the whole mask); 0: dark, does nothing, compiled away */
#endif
#ifndef JLAPP_SOLO
#define JLAPP_SOLO 1                   /* scene 7 is Solo: a tap toggles the current track's solo (JLAPP_ACT_MUTE, which 1); 0: the same */
#endif
#ifndef JLAPP_GRID
#define JLAPP_GRID 0                   /* scene 3 is GRID SPEED (JLAPP_ACT_GRID: the current track's step division 1/4 1/8 1/16 1/32 in turn; the unit says the current one: jlapp_set_grid); the Digitone has no such command: 0, dark */
#endif
#ifndef JLAPP_STEP_MUTE
#define JLAPP_STEP_MUTE 0              /* Mute held + a step pad of the melodic step mode (and a drum lane's) toggles that step's mute (JLAPP_ACT_STEP_MUTE; jdl_step.muted lights it); the Digitone has no such command: 0 */
#endif
#ifndef JLAPP_CHORD_STEP
#define JLAPP_CHORD_STEP 1             /* the melodic step mode's chord gesture (the User 2026-11-29): a step pad held + keys of the quadrant pressed = a chord on that step (the first key replaces what the step held, each further one adds its note; JLAPP_STEP_ADD / JLAPP_STEP_REPLACE). 1 with the fallback below on the Digitone (its STEP has no add yet: the first key replaces with ONE note, the others are ignored, jlapp_set_chord_add), 1 on the FM-1; 0: compiled away */
#endif
#ifndef JLAPP_CHORD_MAX
#define JLAPP_CHORD_MAX 8u             /* the notes a step's chord holds: the Digitone's chord list (8 entries), the FM-1's 4 (a step_t holds 4 notes); the core says CHORD FULL beyond it, the key still sounds */
#endif
#ifndef JLAPP_RECHOLD
#define JLAPP_RECHOLD 1                /* scene 8 HELD clears the current track as the FM-1 panel's REC held does (the ring, then the clear; a tap still arms); 0: a tap only, compiled away */
#endif
#ifndef JLAPP_RECHOLD_UNIT
#define JLAPP_RECHOLD_UNIT 0           /* 1: the unit draws the ring and does the clear itself (JLAPP_ACT_REC_RING, JLAPP_ACT_REC_CLEAR: the FM-1's panel ring, op_input.c); 0: Jank's own, for the Digitone: the progress is a MESSAGE bar and the clear is STEP clears, jank_lpapp.h */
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
#if JLN_TRACKS < 1 || JLN_TRACKS > 16
#error "JLN_TRACKS: 1..16"
#endif
#if JLN_LANE0 + JLN_LANES > 16 || JLN_PARTS > JLN_DRUM_TRACK || JLN_LANES > 12
#error "JLN_PARTS / JLN_DRUM_TRACK / JLN_LANE0 / JLN_LANES: parts before the drum track, its lanes 12 at most, all within 16 tracks"
#endif

/* track t is past the unit's last one: the pads name up to 16 (two rows of 8, the 4x4 quadrant, the mixer's two banks). Constant 0 with 16 tracks */
#define JLN_NO_TRACK(t) (JLN_TRACKS < 16u && (unsigned)(t) >= JLN_TRACKS)
#endif
