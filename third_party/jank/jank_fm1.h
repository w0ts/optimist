/* SPDX-License-Identifier: GPL-3.0-only */
/* OPTIMIST'S OWN (not copied from jank: tools/sync_jank.sh leaves it): the switches jank's Launchpad core is built with for the FM-1
 * (io/launchpad/launchpad.c includes it before jank's files; jank's core/jank_lpunit.h has the Digitone's defaults). jank's tracks:
 * the FM-1's 4, then the drum track's 11 lanes (15; the pads' parts and lanes layout is switched on at run time: jlapp_set_lane_layout
 * in launchpad.c); the clips page with its 4 columns (the patterns are per track); RECORD on (scene 8 arms the FM-1's own record,
 * 2026-11-29), ERASE on (scene 4 held wipes the track as the sequencer plays: seq.c seq_wipe_ext), UNDO on (scenes 1 and 2: the
 * panel's undo and redo, lu_undo), RECORD held (the panel's REC ring, lu_rec_ring), GRID on (scene 3), MUTE and SOLO on (jank's defaults: scenes 6 and 7 over the mixer's masks, lu_mute_set). */
#ifndef JANK_FM1_H
#define JANK_FM1_H
#define JLN_TRACKS 15u
#define JLCL_TRACKS 4u
#define JLAPP_CLIPS 1
#define JLAPP_RECORD 1
#define JLAPP_ERASE 1
#define JLAPP_UNDO 1
#define JLAPP_GRID 1                   /* scene 3: the current track's step division 1/4 1/8 1/16 1/32 (P_SDIV: lp_unit.c lu_grid_set) */
#define JLAPP_STEP_MUTE (FELUCCA_AUTO) /* Mute held + a step pad: the step's mute event (the store's AUTO_SMUTE / AUTO_MUTE: lp_unit.c lu_step_mute); a build without the store has none */
#define JLAPP_CHORD_STEP 1             /* hold a melodic step + keys = a chord on it (the User 2026-11-29): lp_unit.c lu_step ops 4 (replace) and 3 (add) */
#define JLAPP_CHORD_MAX 4u             /* a step_t holds 4 notes (STEP_STORED note[4]) */
#define JLAPP_RECHOLD_UNIT 1           /* Record held (the User 2026-11-29): the panel's own REC ring and clear run it (lp_unit.c lu_rec_ring / lu_rec_clear; jank's core asks JLAPP_ACT_REC_RING / REC_CLEAR) */
#define JLAPP_MSG_MAX 32u              /* a Launchpad message: 31 characters, wrapped on the screen (op_state.c OP_LPMSG_MAX is the same) */
#define JLAPP_TXT_DELETE "DELETE NOTE UNDER PLAYHEAD"   /* the Delete button's message (the Digitone's is shorter: 20 characters) */
/* (JLX_ONLY_X stays 0: the X, Mini MK3, MK2, Pro and the old red / green Launchpads, the owner 2026-12-06: one table, compact) */
#define JLAPP_FIXED_VEL 0              /* no fixed velocity, no prefs (the owner, 2026-11-26) */
#define JANK_LPSTR_H                   /* (memset, memcpy, memcmp: Optimist's unit has them declared already, the release renames them
                                        * to fm1-base's felucca_mem*: jank's own declarations would clash) */
#endif
