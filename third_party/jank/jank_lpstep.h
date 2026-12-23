/* SPDX-License-Identifier: GPL-3.0-only */
/* The Launchpad's two step sequencer modes on the Digitone (owner 2026-11-24): MELODIC (one track, a keyboard) and DRUM (16 tracks to pick from). Same layout, after
 * Launchpad 95's drum step sequencer (its lower-left 4x4 note selector, top 4x8 sequence, lower-right 4x4 loop selector):
 *
 *   rows 8..5 (top 4)    32 steps, as the Digitone shows them: steps 1-8 on the top row, 9-16 below it (one page of 16), then the next page on the two rows below.
 *                        A press toggles the step's trig. A step that holds a trig is GREEN, one without DARK_GREY, one past the pattern's length dark; the step the
 *                        sequencer just played (from the Digitone's note push, 150 ms) WHITE.
 *   rows 4..1, left 4x4  DRUM: the 16 tracks, reading order (track 1 top left): a press selects the track the steps show and edit. MELODIC: a 4x4 keyboard (the
 *                        Note mode's layout, scale and octave): a press selects the note a step press places. Either way the pad also PLAYS (the track's own note /
 *                        the key) while the transport is STOPPED, and does not while it plays (the owner's rule); the start / stop scene button is the Note mode's.
 *   rows 4..1, right 4x4 Launchpad 95's LOOP SELECTOR in BLOCKS OF 8 STEPS (the User 2026-11-29, v2): pad i = (3 - y) * 4 + (x - 4), reading order, is the block of steps 8i .. 8i + 7 (16 pads
 *                        = up to 128 steps; two pads are one default 16-step pattern). A single press moves the view to the window of 32 steps that holds the block (a loop unit: counted from the section's first block; only a section longer than
 *                        the pads has more than one window; paged view: the page of 16, only into the loop); a pad held and a second pressed sets the loop from the lower block to the higher (steps 8 min .. 8 max + 7, cut to the clip); the same pad
 *                        pressed twice within JLST_TAP_MS loops that block alone (8 steps); a range that covers the whole clip clears the loop. Pads BEYOND the clip, up to the
 *                        unit's longest pattern (jlst_ctx.loop_max, a unit that can lengthen: loop_extend), are pressable and shown dim (JLST_COLOR_BLOCK_NEW): a range whose end block
 *                        lies past the clip EXTENDS it to that block's end (JLAPP_ACT_LOOP.len) and loops the range; the new steps are empty. Pads past the unit's longest pattern are
 *                        dark and ignore presses. The loop is asked of the unit (JLAPP_ACT_LOOP) and shown from what the unit says (jlst_set_loop).
 *
 * The parts and lanes layout (the FM-1, jlapp_set_lane_layout, default off: the above as it is): the quadrant is the drum track's 10 lanes alone (YELLOW, the kick at the bottom left,
 * rows 1-3; the top row and the spare pads dark, no part pads: the arrows choose a part); the melodic mode shows it too while the current track is the drum track (docs/launchpad.md, "The parts and lanes layout").
 *
 * Melodic step press: with no key picked yet, as the drum one (the trig with the track's own note); with a key picked, a step with that note is cleared, any other step
 * gets the trig with that note (STEP op 2). Velocity and length stay on the Digitone. The pages come from the Digitone (STEPS), a press is shown at once (the next read
 * does not overwrite it for 300 ms).
 *
 * The chord gesture (JLAPP_CHORD_STEP, the User 2026-11-29: "hold a step on the top 4 rows, and press some keys on the bottom left quadrant to record a chord for the pressed step", then "if I hold
 * a step it should show me the notes on the bottom left quadrant and I can add/remove them"): in the melodic mode a step pad pressed is HELD with nothing written. While it is held the keys of the
 * quadrant that carry a note the step holds are lit PINK (JLST_COLOR_CHORD, from the unit's page: jdl_step.chord, the Digitone's page lists its main note only) and a key TOGGLES its note: a lit one
 * leaves the chord (JDL_STEP_REMOVE; the last one takes the trig away), an unlit one joins it (JDL_STEP_ADD; the trig is placed when there was none), up to JLAPP_CHORD_MAX notes (CHORD FULL, the
 * key still sounds). The step let go ends the gesture; with no key pressed in the hold it was a plain press and acts as it always did (the toggle, or the picked key's note), now at the release.
 * The keys sound as they do outside a hold and do not become the picked key. The first act of a hold has len 1 (the unit's undo level for the whole hold). A unit that cannot add or remove
 * (jlst_ctx.chord_add 0: the Digitone's STEP today) sets or clears the one note it shows, and says NO CHORD EDIT on a step with a chord.
 * Pure; host-tested (tests/test_lpstep.c). */
#ifndef JANK_LPSTEP_H
#define JANK_LPSTEP_H
#include <stddef.h>
#include <stdint.h>
#include "jank_dn2live.h"
#include "jank_lpact.h"
#include "jank_lpnote.h"
#include "jank_lpx.h"
#include "jank_lpunit.h"

#define JLST_VIEW_STEPS 32u            /* the steps the 4 top rows show */
#define JLST_SLOTS 3u                  /* read pages kept: a 32 step window from a multiple of 8 spans up to 3 pages of 16 */
#define JLST_WANT_MAX JLST_SLOTS       /* what jlst_wanted names at most */
#define JLST_PAGES 8u                  /* of 16 steps: the longest pattern the core shows, 128 steps (the Digitone's; the FM-1 has 64: its pads past that stay dark) */
#define JLST_BLOCK 8u                  /* steps of a loop pad */
#define JLST_BLOCKS 16u                /* the loop pads: 16 x 8 = 128 steps */
#define JLST_HEAD_MS JLAPP_PUSH_LIGHT_MS   /* the step that just played is lit this long (150 ms, as a pushed note) */
#define JLST_STALE_MS 600u             /* after a track change the old track's steps stay drawn this long, until the new track's pages come (no dark flash) */
#define JLST_EDIT_HOLD_MS 300u        /* a page read does not overwrite what a press just changed for this long */
#define JLST_KEYS 16u                  /* the left quadrant */

/* Launchpad 95-style palette indexes */
#define JLST_COLOR_ON 21u              /* GREEN: a step with a trig */
#define JLST_COLOR_OFF 1u              /* DARK_GREY: a step without */
#define JLST_COLOR_HEAD 3u             /* WHITE: the step that just played, the picked key */
/* the drum quadrant, as Launchpad 95's drum rack in its step sequencer (SkinMK2.py DrumGroup.PadFilled = YELLOW, StepSequencer.NoteSelector Selected = GREEN, Playing =
 * RED): every track yellow, the track the steps show GREEN, a track pad that is down (auditioning) RED */
#define JLST_COLOR_TRACK_IDLE 13u      /* YELLOW */
#define JLST_COLOR_TRACK_CURRENT 21u   /* GREEN */
#define JLST_COLOR_TRACK_PLAYING 5u    /* RED */
/* the parts and lanes layout (jank_lpunit.h; the FM-1): the top row of the drum quadrant = the parts, LIGHT_BLUE (the selected one bright, the others its THIRD), the rows below the lanes, the
 * lowest lane at the bottom left; the colours of the lanes are the drum quadrant's above */
#define JLST_COLOR_PART 37u            /* LIGHT_BLUE: the selected part */
#define JLST_COLOR_PART_DIM 39u        /* LIGHT_BLUE_THIRD: the others */
#define JLST_COLOR_DRUM_DIM 15u        /* YELLOW_THIRD: the drum track's pad among the parts' (Note mode's track pads, jank_lpapp.h), when it is not the one chosen */
#define JLST_COLOR_MUTED 7u            /* RED_THIRD: a muted lane / track pad, a muted step (the scene button Mute held + a pad, jank_lpapp.h); the muted pad of the current track RED_HALF */
#define JLST_COLOR_MUTED_CURRENT 6u
#define JLST_COLOR_CUE 48u             /* PURPLE: a cued track pad while scene 7 is held (the cue gesture, jank_lpapp.h JLAPP_COLOR_CUE) */
/* The 16 track pads (the User 2026-12-23): Note mode's track pads (TRIGGER, SELECT and the overlays) and the drum step mode's 16 tracks, not the parts and lanes layout. One state
 * shows, muted > cued > selected > plain: muted RED_THIRD, cued PURPLE_THIRD; a muted or cued pad of the selected track the HALF of its hue; the selected track (neither) AMBER; the rest the
 * view's own (YELLOW in TRIGGER, WHITE in SELECT and the drum step mode). A track that plays (its pad down, or a note of it pushed lately) lights its state full: RED, PURPLE, and GREEN for
 * a plain or selected one (jlst_track_pad_colour) */
#define JLST_PAD_PLAIN 3u              /* WHITE: SELECT and the drum step mode's 16 tracks */
#define JLST_PAD_PLAIN_TRIG 13u        /* YELLOW: Note mode's track pads in TRIGGER */
#define JLST_PAD_SELECTED 9u           /* AMBER */
#define JLST_PAD_PLAYED 21u            /* GREEN */
#define JLST_PAD_MUTED 7u              /* RED_THIRD */
#define JLST_PAD_MUTED_SELECTED 6u     /* RED_HALF */
#define JLST_PAD_MUTED_PLAYED 5u       /* RED */
#define JLST_PAD_CUED 51u              /* PURPLE_THIRD (scene 7's dim) */
#define JLST_PAD_CUED_SELECTED 49u     /* PURPLE_HALF */
#define JLST_PAD_CUED_PLAYED 48u       /* PURPLE (scene 7's full) */
uint8_t jlst_track_pad_colour(int muted, int cued, int selected, int played, uint8_t plain);
#define JLST_RT_ALIVE_MS 500u          /* the Digitone's clock counts as running this long after its last tick */
#define JLST_TICKS_PER_STEP 6u         /* MIDI clock: 24 a beat, a step is a sixteenth */
#define JLST_COLOR_PLAYHEAD 45u       /* BLUE: the playhead on a step without a trig; RED (5) on a step that plays */
#define JLST_COLOR_PLAYHEAD_NOTE 5u
#define JLST_COLOR_SECTION 3u         /* the loop selector (a unit that carries out a loop): WHITE (Launchpad palette 3, as JLST_COLOR_HEAD) for a block of the active section, every other pad dark */
#define JLST_COLOR_PAGE_ON 21u        /* PAGED view only (a unit with no loop): a page pad in the view GREEN; out of the view GREEN_THIRD; a block outside a reported loop dark (0) */
#define JLST_COLOR_PAGE_LOOP 23u
#define JLST_COLOR_PAGE_PLAY 48u      /* PAGED view only: the block with the playhead: Launchpad 95's PURPLE (SkinMK2.py LoopSelector.SelectedPlaying = Rgb.PURPLE, ColorsMK2.py Color(48)) */
#define JLST_HOLD_TAP_MS 400u         /* a step pad let go within this with no key pressed is the plain press (the toggle); held longer it only showed the notes and changes nothing */
#define JLST_TAP_MS 400u              /* the same loop pad pressed twice within this (press to press): that block alone is the loop (Launchpad 95: 0.25 s; a hand taps slower, and the FM-1 sees the events once a main-loop pass) */
#define JLST_LOOP_HOLD_MS 600u        /* a loop just asked for is not overwritten by a read of the old one for this long (the unit's write is queued) */
#define JLST_REFUSE_MS 400u           /* a refused loop range: the two pads pressed flash RED (5) this long */
#define JLST_PAD_NONE 255u            /* no loop pad (tap_pad); also: a quadrant pad that stands for no track */

enum jlst_kind { JLST_MELODIC, JLST_DRUM };
enum jlst_say { JLST_SAY_NONE, JLST_SAY_CHORD_FULL, JLST_SAY_NO_CHORD_EDIT };   /* what jlst.say asks the app to say: CHORD FULL, NO CHORD EDIT */
#define JLST_COLOR_CHORD 53u           /* PINK: a key whose note the held step holds */
#define JLST_NOTES_AFTER_MS 80u        /* a key's write is read back (STEP NOTES) this long after it: the Digitone applies a write at its next UI pass, the STEPS read after a write goes at 60 ms */

struct jlst {
    uint8_t kind;                      /* enum jlst_kind */
    uint8_t win;                       /* a loop unit: the section's window the pads show, counted in JLST_VIEW_STEPS from the section's first block (a block pad moves it) */
    uint8_t first_page;                /* PAGED view only (paged): the top rows show pages first_page and first_page + 1. Else the view is the loop's (view_of) and this is unused */
    uint8_t paged;                     /* the unit carries out no loop (jlst_ctx.loop_ok 0): the page pads of the old view. Set by every jlst_pad; a unit tells it at once with jlapp_set_loop_unit */
    int16_t note;                      /* melodic: the key a step press places; -1: none picked */
    uint8_t length;                    /* the pattern's length in steps as the last page said (0: not said: pages_known x 16) */
    uint8_t pages_known;               /* the pattern's pages (of the track last read), 0 until a read says */
    uint8_t loop_start, loop_len;      /* the loop in STEPS (loop_len 0: no loop, the whole pattern plays), the unit's, or what a gesture just asked for */
    uint8_t ext_len;                   /* a clip extension just asked for: the pattern's new length in steps, shown until a read agrees (ext_ms) (0: none) */
    uint32_t ext_ms;
    uint8_t have[JLST_SLOTS];          /* pg[i] holds a page of the track pg[i].track: page pg[i].page, in slot page % JLST_SLOTS */
    uint16_t loop_down;                /* the loop pads held (bit i = block i) */
    uint8_t loop_anchor;               /* the pad held first (valid while loop_down != 0) */
    uint8_t tap_pad;                   /* the loop pad last pressed alone, for the double press (JLST_PAD_NONE: none) */
    uint32_t tap_ms;
    uint32_t loop_ms;                  /* a gesture set the loop at loop_ms (loop_local) */
    uint8_t loop_local;
    uint32_t refuse_ms;                /* a loop range was refused at refuse_ms (refuse_on): its two pads flash RED for JLST_REFUSE_MS */
    uint8_t refuse_on, refuse_a, refuse_b;
    uint32_t pages_ms;                 /* the last page accepted */
    uint8_t stale;                     /* a pushed note played on a step the held page shows without a trig: the page is old, read it again (jlst_take_stale) */
#if JLAPP_CHORD_STEP
    uint8_t hold_on;                   /* the chord gesture: a step pad of the melodic mode is held (hold_k: its pad, 0..31, hold_step: its step, absolute) */
    uint8_t hold_k, hold_step;
    uint32_t hold_ms;                  /* when it was pressed */
    uint8_t hold_keys;                 /* the keys that edited the step this hold (0: a let go step is a plain press) */
    uint8_t notes_due;                 /* the held step's notes are to be read (STEP NOTES): at the hold's start and JLST_NOTES_AFTER_MS after each key; taken by jlst_take_notes_due */
    uint32_t notes_at;                 /* ... not before this time */
    uint8_t say;                       /* a message the app says and clears (enum jlst_say) */
#endif
    uint32_t edit_ms;                  /* a press changed pg at edit_ms (edit_on) */
    uint8_t edit_on;
    int16_t key_note[JLST_KEYS];       /* melodic keyboard pads held: the note they play (-1: up) */
    uint8_t key_track[JLST_KEYS];
    uint16_t track_held;               /* drum: a bit for each track pad that auditions */
    uint8_t head_on, head_track, head_step;   /* the step that played last (absolute step number): shown white while the clock is not known */
    uint32_t head_ms;
    uint8_t run;                       /* the transport runs and the clock is known (jlst_set_clock) */
    uint32_t tick16;                   /* the clock in sixteenth notes since the session's start */
    uint8_t offset;                    /* what a pushed note taught: the Digitone's step = (the clock in sixteenths + offset) mod length */
    uint8_t offset_src;                /* ... for which clock (1 Jank's session beat, 2 the Digitone's own MIDI clock): another source starts from 0 */
    uint8_t rt_run;                    /* the Digitone sent MIDI Start (or Continue) and not Stop since */
    uint32_t rt_ticks;                 /* its MIDI clock ticks since its Start (24 a beat, 6 a sixteenth) */
    uint32_t rt_last_ms;               /* its last clock tick: the clock is alive for JLST_RT_ALIVE_MS after it */
    uint32_t rt_clocks, rt_starts, rt_stops;   /* counted for diag */
    struct jdl_page pg[JLST_SLOTS];    /* (last: short offsets for the rest) */
};

/* what the pad logic needs from the rest of the Launchpad app */
struct jlst_ctx {
    struct jln *n;                     /* the layout, octave and the CURRENT TRACK (a drum track pad sets it) */
    const struct jln_scale *scale;
    uint8_t can_play;                  /* live control with PLAY: a quadrant pad may play */
    uint8_t transport_playing;         /* the clock runs: the quadrant pads only select */
    uint32_t now_ms;
    const struct jlapp_recent *recent; /* what the Digitone played lately (jlapp_on_push): the quadrant flashes it */
    unsigned recent_n;
    uint8_t loop_ok;                   /* the unit can carry out a loop (JLAPP_ACT_LOOP): else the loop pads only move the view */
    uint8_t loop_extend;               /* ... and lengthen the clip (JLAPP_ACT_LOOP.len) up to loop_max steps: the pads beyond the clip are pressable */
    uint8_t loop_max;                  /* the unit's longest pattern in steps (up to 128); read only with loop_extend */
    uint8_t loop_per_track;            /* drum mode: the unit keeps a loop for each track (the act says so, op 1); else one for the whole pattern (op 0; the Digitone's) */
    uint8_t loop_whole;                /* the unit plays a loop right only when its length in steps divides the pattern's length (the Digitone's routine): else the range is refused (jlst_loop_valid) */
    uint8_t lanes;                     /* the parts and lanes layout is on (jlapp_set_lane_layout): the drum quadrant is the parts row and the lanes; a melodic step mode on the drum track shows it too */
    uint8_t recording;                 /* the unit's live record is armed or running (the Record button is lit): with the lanes layout the quadrant's pads play while the transport runs, to be recorded */
    uint8_t mute_held;                 /* the Mute scene button is held (jank_lpapp.h): a step pad press mutes that step (JLAPP_ACT_STEP_MUTE) instead of toggling its trig */
    uint32_t mute;                     /* bit t: jank's track t is muted: its pad shows JLST_COLOR_MUTED (the unit's masks, jlapp_set_masks / the Digitone's MIXER) */
    uint8_t cue_held;                  /* scene 7 is held for the cue gesture (jank_lpapp.h): the drum quadrant's cued track pads show JLST_COLOR_CUE */
    uint32_t cue;                      /* bit t: jank's track t is cued (the mixer's cue state, jlmx.cue) */
    uint8_t cue_shown;                 /* the unit reports its cue (the Digitone's protocol 14, jlmx.cue_unit): the 16 track pads show `cue` in purple, held or not (jlst_track_pad_colour) */
    uint8_t chord_add;                 /* the unit can add a note to a step's chord (JDL_STEP_ADD: the FM-1 always, the Digitone while jdl.chord_ok): else a hold's later keys are ignored */
    uint8_t step_mute;                 /* the unit mutes a step (JLAPP_STEP_MUTE and the Digitone has not refused STEP MUTE: jlapp_set_step_mute): else a step pad press with Mute held does nothing */
    uint8_t deleting;                  /* the Delete scene button is held (owner 2026-11-24): a step pad press clears that step, whatever it held, and never sets one */
#if JLAPP_UNIT_RT
    uint8_t chord_max;                 /* the unit's chord size (struct jlunit; else JLAPP_CHORD_MAX) */
#endif
};

void jlst_init(struct jlst *s, enum jlst_kind kind);

/* A loop of `n` steps from step `start` in a pattern of `len` steps (the length AFTER an extension) for a unit that needs whole repeats (jlst_ctx.loop_whole): n (a loop that
 * reaches past len is cut to it) must divide len. 1: allowed (the whole pattern always: it clears the loop); 0: refused, also when len or n is 0 or start is past len */
int jlst_loop_valid(unsigned len, unsigned start, unsigned n);

/* a pad (x 0..7 left to right, y 0..7 from the bottom) pressed (value > 0) or released: acts for the Digitone, at most max (2 at most are made: a drum track pad
 * selects and plays). Returns how many. A press with no room (max < 2 for a drum pad) changes nothing */
/* the parts and lanes layout's lower-left 4x4 (the drum step mode's and, on the drum track, Note mode's): the track of the pad (x, y), pad row 0 the bottom: row 3 the parts P1..P3, rows 2..0 the
 * lanes (the kick at the bottom left, reading left to right then upward); JLST_PAD_NONE for a spare pad or one outside the 4x4 */
uint8_t jlst_lanes_track(uint8_t x, uint8_t y);
/* the track a pad of the left quadrant stands for while the quadrant is the tracks (the drum mode: every track, or the lanes), JLST_PAD_NONE for a keyboard key or a spare pad (Mute held + such a pad) */
uint8_t jlst_pad_track(const struct jlst *s, const struct jlst_ctx *c, uint8_t x, uint8_t y);
size_t jlst_pad(struct jlst *s, const struct jlst_ctx *c, uint8_t x, uint8_t y, uint8_t value, struct jlapp_act *out, size_t max);

/* The loop the unit reports for the shown track, in steps (len 0: none), from its STEPS / status answer or its own sequencer. The view moves inside it (first_page);
 * a loop just asked for by a gesture holds for JLST_LOOP_HOLD_MS. An old Digitone that sends no loop reads as none (0, 0) */
void jlst_set_loop(struct jlst *s, uint8_t start, uint8_t len, uint32_t now_ms);

/* which pages of the current track to read now: pages[0..n); the first page is always one that exists once the pattern's length is known (page 0 before that) */
size_t jlst_wanted(const struct jlst *s, uint8_t pages[JLST_WANT_MAX]);
/* 1 while a page to show is missing or belongs to another track than `track` (it was just switched): the firmware then reads at once, not at its next tick */
int jlst_urgent(const struct jlst *s, uint8_t track);
int jlst_take_stale(struct jlst *s);   /* 1 once after a pushed note showed the held page is old (the Digitone changed a step): the unit reads the pages now */
/* a page the Digitone answered (jdl_take_page); `track` is the current track: a page of another track is dropped. The steps on the pads are the previous track's until
 * its pages come (jlst_frame draws them for JLST_STALE_MS), but a press only acts on pages of the current track */
void jlst_on_page(struct jlst *s, uint8_t track, const struct jdl_page *pg, uint32_t now_ms);
/* The chord gesture's own read (STEP NOTES, 74): 1 once when the held step's notes are to be read now (at the start of the hold, and JLST_NOTES_AFTER_MS after each key; *step = the step, absolute),
 * else 0; never periodic. jlst_on_step_notes: the Digitone's answer for `track` (the current one): all of the held step's notes (the pads then light every one PINK, and a key edits that list). An answer
 * for another step, after the hold ended, or while a newer read is due (it is older than the last key) is dropped */
struct jdl_step_notes;
int jlst_take_notes_due(struct jlst *s, uint32_t now_ms, uint8_t *step);
void jlst_on_step_notes(struct jlst *s, uint8_t track, const struct jdl_step_notes *sn);
/* a pushed note of the current track played step `step` (absolute, 0..127) */
void jlst_on_push(struct jlst *s, uint8_t track, uint8_t step, uint32_t now_ms);
/* The playhead (owner 2026-11-24: like Launchpad 95's, on the step rows): Jank is the clock, so it knows where the sequencer is: tick16 = the session's beat x 4 (sixteenth
 * notes); the Digitone's own playing-step byte is wrong on firmware 1.12. The step is (tick16 + offset) mod the pattern's length; a pushed note (its step is exact) corrects
 * the offset. BLUE on a step with no trig, RED on one that plays (Launchpad 95's metronome and playing colours). Not running: only the step that just played, white */
void jlst_set_clock(struct jlst *s, int running, uint32_t tick16);
/* The Digitone's own MIDI transport (owner 2026-11-24: "the playhead is not shown" when the sequencer was started on the Digitone, not from Jank): a real-time byte it sent
 * (0xFA Start, 0xFB Continue, 0xFC Stop, 0xF8 clock). While its clock ticks the playhead follows IT (6 ticks a sixteenth from its Start), whoever started it; else Jank's
 * session beat (jlst_set_clock). Read-only and channel-free: real-time bytes carry no channel. */
#if JLAPP_HAS_DN2                      /* (jank's: the Digitone's clock) */
void jlst_on_rt(struct jlst *s, uint8_t byte, uint32_t now_ms);
#endif

/* the pads held end (the Launchpad went away or the mode changed): acts, at most max */
size_t jlst_release(struct jlst *s, struct jlapp_act *out, size_t max);

/* the 64 pads of the mode (led[JLX_PAD0 ..]) */
void jlst_frame(const struct jlst *s, const struct jlst_ctx *c, struct jlx_frame *f);
#endif
