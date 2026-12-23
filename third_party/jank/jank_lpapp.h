/* SPDX-License-Identifier: GPL-3.0-only */
/* Launchpad X -> Digitone II, Note mode: what a pad press asks of the Digitone, what the buttons do, what the pads show, and the short messages that say what a
 * press did. Pure: it takes decoded Launchpad events and the Digitone's live-control news, and gives back acts (jlapp_act), an LED frame (jank_lpx.h) and
 * messages; the USB side is firmware/main. Host-tested (tests/test_lpapp.c). Another unit (the FM-1) builds it with its own configuration (jank_lpunit.h: its
 * tracks, the clips page) and an adapter of its own: docs/launchpad.md, "Using the core on another unit" (tests/test_lpunit.c).
 *
 * SysEx only (owner 2026-11-24): the Digitone is played and told what track to use through its live control (jank_dn2live.h, SETTINGS > SYSTEM > USB CONFIG >
 * REMOTE CONTROL ON), never through MIDI channels, which depend on how the Digitone is set up and would mix with the MIDI it gets otherwise. Without live
 * control, or without its PLAY command, the pads play nothing and say why (a message).
 *
 * Note mode: a pad plays its note on the current track (PLAY); up / down = octave; left / right = the previous / next track, one at a time, no wrap, and the
 * Digitone's active track follows. For JLAPP_SELECT_MS after a track press the 16 bottom pads show the track, laid out as the Digitone's trig keys: tracks 1..8 in the upper of the two rows, 9..16 in the lower, the chosen
 * one white. Lights come from the Digitone's own note push: a pad lights while its pitch on the current track (a track pad: its track) sounded in the last
 * JLAPP_PUSH_LIGHT_MS, and a pad that is down is lit; every pad with the same pitch lights (the layouts overlap).
 *
 * Left and right together (owner 2026-11-24) switch FOLLOW: the Launchpad's current track follows the Digitone's (read every JLAPP_FOLLOW_MS, jdl_track_read) as
 * well as the other way round; left and right then show in AMBER. The two presses make no track step. Not available (a message) while the Digitone cannot be asked.
 *
 * Scale page (hold Note): Launchpad 95's scale editor instead of notes, rows from the top: 1 the absolute-root and horizontal toggles (pads 1, 2), fixed velocity (pad 3), the layouts
 * (pads 5 chords, 6 diatonic, 7 chromatic) and the TRACK PADS switch (pad 8); 2 the black keys, the relative scale (pad 3) and the circle of fifths back (pad 7);
 * 3 the white keys C to B and the circle of fifths forward (pad 8); 4 the scale pages (three amber pads); 5 and 6 the scales (jank_lpscales.h); 7 and 8 the 16 tracks, a press
 * SELECTS one (owner 2026-11-24: the octave row is gone, up / down do the octave): tracks 1-8 on row 7, 9-16 on row 8, WHITE, the selected one AMBER. Releasing Note goes back to playing.
 * TRACK PADS (owner 2026-11-25: "should cycle between: on/trigger/select"): pad 8 cycles OFF -> TRIGGER -> SELECT (-> SPLIT). With them on, the two bottom rows are the 16 tracks
 * and the note layout moves up to the six rows left. TRIGGER: a pad plays its track on its own default note (PLAY's op 2), lit as the drum quadrant (YELLOW, the
 * current track GREEN, one that sounds RED). SELECT: a pad selects its track (as the scale page's track rows), lit WHITE, the current track AMBER, one that sounds RED.
 * SPLIT (the User 2026-12-23): the upper row (tracks 1-8) as TRIGGER, the bottom row (9-16) as SELECT, each row lit as its mode. The cycle is then OFF -> TRIGGER -> SELECT -> SPLIT;
 * the parts and lanes layout (4 tracks, one row) skips SPLIT.
 *
 * Messages (what the Launchpad 95 shows in Live's status bar): each change of the scale page, each octave and track step, FOLLOW, and a press that cannot play
 * leave a message of at most JLAPP_MSG_MAX - 1 characters, upper case, 7-bit; the newest replaces an unread one. The firmware shows it on Jank's own screen if
 * it has one, else on the Digitone. */
#ifndef JANK_LPAPP_H
#define JANK_LPAPP_H
#include <stddef.h>
#include <stdint.h>
#include "jank_dn2live.h"
#include "jank_lpact.h"
#include "jank_lpmix.h"
#include "jank_lpnote.h"
#if JLAPP_HAS_CLIPS
#include "jank_lpclips.h"               /* the Session page: the unit's clips (jank_lpunit.h) */
#endif
#if JLAPP_HAS_DN2
#include "jank_lpsess.h"                /* the Session page: the Digitone's patterns */
#endif
#include "jank_lpstep.h"
#if JLAPP_HAS_DN2
#include "jank_lptrans.h"               /* the Digitone's transport (another unit has its own) */
#endif
#include "jank_lpx.h"

/* The colours are Launchpad 95's (SkinMK2.py), as palette indexes (manual p. 12) under the names its ColorsMK2.py gives them; "on" is the bright one and "off"
 * its THIRD: the scale page's Horizontal and Key are green, AbsoluteRoot, Mode (the layouts) and Octave are red, Modus (the scales) is blue, and the relative
 * scale and the circle of fifths are plain BLUE; Note mode's arrows (Note.Octave) are green, dim at a limit, and the Note mode button (Mode.Note) LIGHT_BLUE. */
#define JLAPP_GREEN 21u
#define JLAPP_GREEN_THIRD 23u
#define JLAPP_RED 5u
#define JLAPP_RED_THIRD 7u
#define JLAPP_BLUE 45u
#define JLAPP_BLUE_THIRD 47u
/* Custom, by the step mode it leads to (owner 2026-11-25: "yellow for drum mode, deep blue for note mode"): full while that step mode is on, third otherwise */
#define JLAPP_COLOR_CUSTOM_MELODIC JLAPP_BLUE
#define JLAPP_COLOR_CUSTOM_MELODIC_DIM JLAPP_BLUE_THIRD
#define JLAPP_COLOR_CUSTOM_DRUM 13u                  /* YELLOW */
#define JLAPP_COLOR_CUSTOM_DRUM_DIM 15u              /* YELLOW_THIRD */
#define JLAPP_AMBER 9u
#define JLAPP_AMBER_THIRD 11u
#define JLAPP_COLOR_FIXED_VEL JLAPP_AMBER            /* the Note page's pad 3, fixed velocity on (my pick, not the owner's yet) ... */
#define JLAPP_COLOR_FIXED_VEL_OFF JLAPP_AMBER_THIRD  /* ... and off */

#define JLAPP_PADS 64u
#define JLAPP_SCALES_PER_PAGE 16u                    /* the scale page shows the unit's scales two rows of eight at a time, on pages picked by pads on the row above them (the Digitone's 36: three) */
#define JLAPP_TRACK_ROWS ((JLN_TRACKS + 7u) / 8u)    /* the track pads: the bottom rows, 8 tracks a row (the Digitone's 16: two) */
#define JLAPP_NOTE_TRACKS (JLN_DRUM_TRACK + 1u)      /* the parts and lanes layout: the tracks the arrows and the track pads switch between (the parts and the drum track) */
#define JLAPP_SELECT_MS 1000u                        /* the bottom 16 pads show the chosen track this long after left / right */
#define JLAPP_FOLLOW_MS 250u                         /* FOLLOW asks the Digitone for its active track this often */
#define JLAPP_FOLLOW_HOLD_MS 500u                    /* ... and does not trust an answer this long after the Launchpad chose a track (the Digitone takes a select at its next UI pass) */
/* (JLAPP_MSG_MAX, the message's size with its NUL: jank_lpunit.h) */
/* The track pads (the 16 bottom pads while the track is shown, and the track pads mode), the User 2026-12-23 (jank_lpstep.h jlst_track_pad_colour): every track WHITE (SELECT, the
 * overlays) or YELLOW (TRIGGER, owner 2026-11-25: "yellow (like drum sequencer yellow)"), the selected one AMBER, a track that is playing (or held) GREEN; muted RED_THIRD / RED_HALF selected
 * / RED played, cued PURPLE_THIRD / PURPLE_HALF selected / PURPLE played; muted > cued > selected > plain. */
#define JLAPP_COLOR_TRACK_IDLE JLST_PAD_PLAIN            /* WHITE (3) */
#define JLAPP_COLOR_TRACK_CURRENT JLST_PAD_SELECTED      /* AMBER (9) */
#define JLAPP_COLOR_TRACK_PLAYING JLST_PAD_PLAYED        /* GREEN (21) */
#define JLAPP_COLOR_TRIG_IDLE JLST_PAD_PLAIN_TRIG        /* YELLOW (13): the track pads in TRIGGER */
/* the track pads' modes, in the switch's order; the numbers are stored (jank_lpprefs.c): an older stored value keeps its meaning. SPLIT (the User 2026-12-23: "the first 8 tracks are in
 * trigger mode and bottom 8 are in select mode", drums on 1-8, synths on 9-16): the upper track row (tracks 1-8) as TRIGGER, the bottom row (9-16) as SELECT */
enum jlapp_tracks { JLAPP_TRACKS_OFF, JLAPP_TRACKS_TRIGGER, JLAPP_TRACKS_SELECT, JLAPP_TRACKS_SPLIT, JLAPP_TRACKS_MODES };
#define JLAPP_SPLIT_TRIGGERS 8u                      /* SPLIT: the tracks below this trigger (the upper track row), the others select */
#define JLAPP_COLOR_TRACKS_SPLIT JLAPP_AMBER         /* the switch in SPLIT: AMBER 9 (my pick: neither Note mode's light blue, TRIGGER's yellow nor SELECT's white) */

/* the arrow buttons' and the mode button's palette indexes: Note.Octave On / Off, and Mode.Note On (LIGHT_BLUE) */
#define JLAPP_COLOR_ARROW_ON JLAPP_GREEN             /* a direction that can still be taken */
#define JLAPP_COLOR_ARROW_OFF JLAPP_GREEN_THIRD      /* at the limit: the lowest or highest octave, the first or last track */
#define JLAPP_COLOR_FOLLOW_ON JLAPP_AMBER            /* left / right while FOLLOW is on; dim at the first or last track */
#define JLAPP_COLOR_FOLLOW_OFF JLAPP_AMBER_THIRD
#define JLAPP_COLOR_MODE 37u
#define JLAPP_COLOR_MODE_DIM 39u            /* the Note button while a step mode is on: LIGHT_BLUE_THIRD */

/* the hosted devices that matter here, told apart by their USB product string (jank's: another unit tells its devices apart its own way, a Launchpad with jlx_model_find) */
enum jlapp_role { JLAPP_OTHER, JLAPP_LPX, JLAPP_DN2 };
#if JLAPP_HAS_DN2
enum jlapp_role jlapp_role_from_name(const char *product);
/* which of a device's USB-MIDI streaming interfaces is the one to use (0 = the first). The Launchpad X has only one (diag ifs:1: "DAW" and "MIDI" are its two
 * CABLES, not two interfaces), so 1 is clamped to that one; the cable matters, not the interface: usb_lp.c sends on cable 1, the MIDI port */
unsigned jlapp_midi_interface_index(enum jlapp_role r);
#endif

struct jlapp_held {
    int16_t note;                      /* -1: the pad is up */
    uint8_t track;                     /* the track it was played on: its end goes there, whatever the track is by then */
};

/* Modes (owner 2026-11-24): the Note button (a tap, shorter than JLAPP_TAP_MS) is Note mode; Custom goes to the step modes and cycles melodic <-> drum
 * (jank_lpstep.h); held, the Note button is the scale page in every mode. Scene button 5 (side index 4) starts / stops the transport, as Launchpad 95's Note mode (the Digitone's or Jank's session: jank_lptrans.h).
 * Up / down are the octave in Note mode and in melodic step, nothing in drum step. */
enum jlapp_rh { JLAPP_RH_NONE, JLAPP_RH_DOWN, JLAPP_RH_RING, JLAPP_RH_CLEARING, JLAPP_RH_DONE };   /* Record: up; down (a tap or the start of a hold); the ring fills; the Digitone's clear runs; held on, nothing more */
enum jlapp_mode { JLAPP_MODE_NOTE, JLAPP_MODE_STEP, JLAPP_MODE_MIXER, JLAPP_MODE_PALETTE, JLAPP_MODE_SESSION };
/* The Session button (owner 2026-11-25): a short press (let go within JLAPP_SESSION_HOLD_MS) is the Session page (jank_lpsess.h: the Digitone's patterns; again: back to the
 * mode it came from); HELD for JLAPP_SESSION_HOLD_MS it opens the colour chart (owner 2026-11-24: "put all the colors in there, it will help us to pick colors"), at once
 * while still held: the Launchpad X's 128 palette indexes on the 64 pads, two pages, indexes 0-63 (reading order, 0 top left); in the chart a Session press shows 64-127,
 * the next goes back to the mode it came from; a pad pressed says its index (COLOUR 51). Note, Custom and Capture leave both as always. Session is lit: WHITE on the page or
 * in the chart, DARK_GREY (dim) otherwise. On the Session page the scene buttons are Note mode's (5 start / stop, 6 Delete, 8 Record; the rest dark): the page has no use
 * for them, and they stay where the hand knows them (the mixer is the one page that takes them over, for its views). */
#define BUTTON_SESSION_IDX 4u
#define JLAPP_SESSION_HOLD_MS 1000u
#define JLAPP_PALETTE_PAGES 2u
#define JLAPP_COLOR_PALETTE_ON 3u
#define JLAPP_COLOR_PALETTE_OFF 1u
#define BUTTON_CAPTURE_IDX 7u               /* the top button that enters the mixer (Launchpad 95's mixer button is the last one too) */
#define JLAPP_TAP_MS 400u
#define JLAPP_SIDE_UNDO 0u                  /* scene 1 (the User 2026-11-29, the FM-1: "we use top ones"): UNDO, scene 2 REDO, in Note and the step modes (JLAPP_UNDO; the mixer's scenes are views, the Session page keeps them dark).
                                             * AMBER_THIRD / LIGHT_BLUE_THIRD lit, AMBER / LIGHT_BLUE for JLAPP_UNDO_FLASH_MS after a press that did something; an empty stack says EMPTY, flashes nothing */
#define JLAPP_SIDE_REDO 1u
#define JLAPP_UNDO_FLASH_MS 150u
#define JLAPP_COLOR_UNDO 9u                 /* AMBER */
#define JLAPP_COLOR_UNDO_DIM 11u            /* AMBER_THIRD */
#define JLAPP_COLOR_REDO 37u                /* LIGHT_BLUE */
#define JLAPP_COLOR_REDO_DIM 39u            /* LIGHT_BLUE_THIRD */
#define JLAPP_SIDE_START_STOP 4u            /* the side buttons, top (scene 1) = 0: scene 5 */
#define JLAPP_SIDE_DELETE 3u                /* scene 4 (owner 2026-11-24 on scene 6; the User 2026-11-29 moved it to scene 4: the scene buttons of Note and the step modes are 1 undo, 2 redo, 3 grid speed, 4 erase, 5 play/pause, 6 mute, 7 solo, 8 record): held, the Digitone erases the track's steps as its playhead passes; Note and step modes (the mixer's scene 4 is a view).
                                             * Scene 8 will be Record, lit once the Digitone has a record command (dn2-wishes stage 7) */
#define JLAPP_SIDE_RECORD 7u                /* scene 8 (owner 2026-11-24, red): the Digitone's own live record, RECORD 58 (dn2-wishes stage 7); Note and step modes. RED when armed or recording, RED_THIRD
                                             * when not, dark on a Digitone that has no RECORD. It does not start the sequencer: it arms, and recording runs while the sequencer plays */
/* Record HELD (the User 2026-11-29: "on FM1 holding REC for 5 sec with a circle filling up is super nice. we should have the same on fm1 and dn2 via launchpad"): what the FM-1 panel's REC held does (op_input.c rec_held,
 * op_state.c RH_ARM_MS / RH_CLEAR_MS: read as 0.7 s + 1.3 s, 2.0 s in all, not 5). A tap arms as ever, at the press. Held JLAPP_RECHOLD_ARM_MS the tap's arm is undone (the state before the press is put back) and the ring starts;
 * JLAPP_RECHOLD_CLEAR_MS later the current track is cleared (the track the ring began on; a track change while it fills cancels it), one undo level; let go before, nothing is done and the ring is gone.
 * JLAPP_RECHOLD_UNIT 1 (the FM-1): the unit's panel ring (JLAPP_ACT_REC_RING) and clear (JLAPP_ACT_REC_CLEAR). 0 (the Digitone): the ring is a MESSAGE bar of JLAPP_RECHOLD_BARS steps ("CLEAR T3 ###....."), and at the
 * end the core clears every step of that track that holds a trig with STEP clears (the trigs were read in during the ring: STEPS), JLAPP_RECHOLD_CHUNK a pass, one JLAPP_RECHOLD_GAP_MS apart, the last ones again when the
 * Digitone says its write queue is full (jlapp_set_step_busy); locks, conditions and motion are not touched by a STEP clear. Both are driven by jlapp_pump_acts (call it often, after jlapp_tick). */
#define JLAPP_RECHOLD_ARM_MS 700u
#define JLAPP_RECHOLD_CLEAR_MS 1300u
#define JLAPP_RECHOLD_BARS 8u
#define JLAPP_RECHOLD_CHUNK 6u
#define JLAPP_RECHOLD_GAP_MS 40u
#define JLAPP_RECHOLD_SCAN_MS 2000u         /* the clear waits this long for the steps' pages, then clears what it has read */
#define JLAPP_RECORD_HOLD_MS 1000u          /* after a press the Digitone's older LIVE STATUS is not allowed to put the light back */
/* scene 3 GRID SPEED, 6 MUTE, 7 SOLO (the User 2026-11-29; Note and the step modes; the mixer's scenes are views, the Session page keeps them dark). The unit's switches: jank_lpunit.h JLAPP_GRID, JLAPP_MUTE, JLAPP_SOLO, JLAPP_STEP_MUTE.
 * GRID: each press takes the current track's step division on to the next of 1/4 1/8 1/16 1/32 (and back to 1/4) (JLAPP_ACT_GRID; the unit says the track's own with jlapp_set_grid; a division that is none of them goes to 1/16), says GRID 1/16; PURPLE_THIRD lit,
 * PURPLE for JLAPP_GRID_FLASH_MS after a press. MUTE: RED_THIRD, RED while held or while a track is muted (the User 2026-12-23: the muted pads' hue; full / dim as scene 7's cue), a pad toggles a mute: the drum step mode's lane (or track) pad, Note mode's track pad (the bottom rows are the track pads while it is held; the drum track's lane
 * pads), the melodic step mode's step (the notes stay, it does not play: JLAPP_ACT_STEP_MUTE; a drum lane's hit the same); let go, the mutes stay as set. A muted track / lane pad is RED_THIRD (JLAPP_COLOR_MUTED_PAD) wherever it shows, a muted step too (the 16 track pads: jlst_track_pad_colour).
 * SOLO: a tap toggles the current track's solo (a lane being the current track in the drum step mode: that lane; the drum track in Note mode: the whole drum track); BLUE bright (the mixer's solo colour) while it is soloed, BLUE_THIRD otherwise.
 * CUE (the User 2026-12-22: "scene 7th (solo) could act as CUE mode (hold and press track), button in purple dim/full (when cued), in note mode and 16 track step seq"): with a Digitone that has the track cue
 * (protocol 14, jlmx.cue_unit) scene 7 HELD + a track pad toggles that track's cue (Note mode's bottom rows, which are the track pads while it is held, as with Mute; the drum step mode's 16 track pads):
 * the mixer's one cue state (jlmx_cue_toggle, JLAPP_ACT_CUE, CUE SET 76; several tracks at once on a Digitone with the multi-track cue), it says CUE TRACK 3 / UNCUE TRACK 3; the 16 track pads show the cue
 * held or not (PURPLE_THIRD, PURPLE_HALF the selected track, PURPLE while it plays: jlst_track_pad_colour). The button is PURPLE_THIRD while no track is cued, PURPLE while one is (the Digitone's mask).
 * SOLO DROPPED FROM THE DIGITONE (the User 2026-12-22, jlmx.no_solo): on the Digitone scene 7 is this cue gesture only, its cue there or not (without it a track pad says CUE NOT READY and sends
 * nothing); a tap alone does nothing; the Mixer's solo pads are cue pads or nothing (jank_lpmix.h jlmx_set_no_solo); a solo set on its panel is said once, SOLO ON THE DN2 (jlapp_on_mixer).
 * The FM-1 keeps Solo as above. */
#define JLAPP_SIDE_GRID 2u
#define JLAPP_SIDE_MUTE 5u
#define JLAPP_SIDE_SOLO 6u
enum jlapp_grid { JLAPP_GRID_4, JLAPP_GRID_8, JLAPP_GRID_16, JLAPP_GRID_32, JLAPP_GRIDS, JLAPP_GRID_OTHER = 255 };   /* 1/4 1/8 1/16 1/32; a division that is none of them */
#define JLAPP_GRID_FLASH_MS 150u
#define JLAPP_COLOR_GRID 48u                /* PURPLE (the mixer's send colour: scene 3 is its delay send) */
#define JLAPP_COLOR_GRID_DIM 51u
#define JLAPP_COLOR_MUTE 5u                 /* RED (the User 2026-12-23: "as mute color is red, 6th scene button can be red"; was Launchpad 95's YELLOW 13 / 15) */
#define JLAPP_COLOR_MUTE_DIM 7u             /* RED_THIRD */
#define JLAPP_COLOR_SOLO JLMX_COLOR_SOLO    /* BLUE: the mixer's solo */
#define JLAPP_COLOR_SOLO_DIM JLMX_COLOR_NOSOLO
#define JLAPP_COLOR_CUE JLAPP_COLOR_GRID    /* PURPLE (48) / PURPLE_THIRD (51): scene 7 while a track is cued / none is (the User 2026-12-22: "purple dim/full"); the pair is jank's purple full / third */
#define JLAPP_COLOR_CUE_DIM JLAPP_COLOR_GRID_DIM
#define JLAPP_COLOR_MUTED_PAD JLST_COLOR_MUTED   /* RED_THIRD: a muted track / lane pad or step; the muted one that is the current track RED_HALF (jank_lpstep.h) */
#define JLAPP_COLOR_MUTED_CURRENT JLST_COLOR_MUTED_CURRENT
#define JLAPP_PINK 53u                     /* the Delete button: PINK held, PINK_THIRD otherwise (my pick, the owner asked for one) */
#define JLAPP_PINK_THIRD 55u
#define BUTTON_CUSTOM_IDX 6u

/* (the small fields first, the arrays and the modes' own structs last: short offsets make shorter code on the 32-bit units) */
struct jlapp {
    struct jln n;
    uint8_t mode;                      /* enum jlapp_mode */
    uint8_t page;                      /* the Note button is held: the pads are the scale page */
    uint8_t live_state;                /* enum jdl_state, as the firmware last told (jlapp_set_live) */
    uint8_t push;                      /* live control is on: the lights come from its note push */
    uint8_t can_play;                  /* live control is on and PLAY is there: a press can play */
    uint8_t chord_add;                 /* the unit takes JDL_STEP_ADD / REMOVE (jlapp_set_chord_add): 1 until it says it cannot (a Digitone build without STEP ops 3 / 4) */
    uint8_t step_mute_ok;              /* the unit mutes a step (jlapp_set_step_mute): 1 until it says it cannot (a Digitone build without STEP MUTE) */
    uint8_t step_notes;                /* the unit answers STEP NOTES (jlapp_set_step_notes): 0 until it says so (the FM-1 lists a step's notes itself) */
    uint32_t chord_full_seen;          /* the Digitone's count of chord ops it refused as a full chord (jlapp_set_chord_refused) already said */
    uint8_t loop_ok;                   /* the unit carries out JLAPP_ACT_LOOP (jlapp_set_loop_unit): else the step modes' loop pads only move the view */
    uint8_t loop_whole;                /* ... only a loop whose length in steps divides the pattern's length (jlapp_set_loop_whole) */
    uint8_t loop_extend, loop_max;     /* ... and lengthens the clip up to loop_max steps (jlapp_set_loop_unit) */
    uint8_t loop_per_track;            /* ... with a loop for each track in the drum mode (else one for the whole pattern) */
    uint8_t play_ok;                   /* PLAY has not been refused */
    uint8_t read_ok;                   /* the Digitone can be asked for its active track */
    uint8_t follow;                    /* FOLLOW is on */
    uint8_t track_pads;                /* enum jlapp_tracks: the two bottom rows are the 16 tracks, to trigger or to select (page switch, pad 8) */
    uint8_t step_kind;                 /* enum jlst_kind: the step mode Custom goes to (and the one last used) */
    uint8_t transport;                 /* the clock runs (set by the firmware) */
    uint8_t beat_ok;                   /* the session's beat is known (jlapp_set_beat) */
    uint8_t scale_page;                /* which 24 scales the page shows (0: 1-24, 1: 25-36); the page of the scale in use when the page opens or the scale changes */
    uint8_t minor_idx;                 /* the minor scale the relative pad returns to (jank_lpscales.h index) */
    uint8_t note_used;                 /* a page pad was pressed while the Note button was held: its release is not a tap */
    uint8_t buttons;                   /* bit 0 left, bit 1 right: held (for the two together) */
    uint8_t before[2];                 /* the track before the left / right press (the pair puts it back) */
    uint8_t select_on;                 /* the bottom pads show the track since select_ms */
    uint8_t hold_on;                   /* the Launchpad itself chose a track at hold_ms */
    uint8_t why_on;                    /* "why the pads do not play" was said at why_ms */
    uint8_t masks_own;                 /* the unit says the masks itself (jlapp_set_masks) */
    uint8_t mute_on;                   /* the Mute button is held: a pad press mutes (JLAPP_MUTE) */
    uint8_t cue_on;                    /* scene 7 is held with the Digitone's cue there: a track pad cues (JLAPP_SOLO, the cue gesture) ... */
    uint8_t cue_used;                  /* ... and a track pad was pressed meanwhile: its release is no solo tap */
    uint32_t solo_seen;                /* the Digitone's solo mask as last reported (jlapp_on_mixer): a new bit says SOLO ON THE DN2 once */
    uint8_t grid_ok;                   /* the unit changes the division (jlapp_set_grid_ok): 1 until it says it cannot (a Digitone build without GRID SPEED): the button is dark and does nothing */
    uint8_t grid_have, grid_all, grid_track, grid_req;   /* the Digitone's GRID answer came (jlapp_on_grid) for grid_track; grid_all: one speed for the whole pattern (mode byte 0: the message says ALL); the track a read was last asked for (grid_req) */
    uint8_t grid, grid_on;             /* the current track's step division (enum jlapp_grid, JLAPP_GRID_OTHER: none of them; the unit says it every pass: jlapp_set_grid); grid_on: the button flashes since grid_ms */
    uint32_t grid_ms;
    uint8_t can_undo, can_redo;        /* the unit has a level to step back / forward (jlapp_set_undo); a press with none says EMPTY */
    uint8_t undo_which;                /* 1 UNDO, 2 REDO: the button flashing since undo_ms (JLAPP_UNDO_FLASH_MS), 0: none */
    uint32_t undo_ms;
    uint8_t erase_on, erase_track;     /* the Delete button is held, and the track it erases (the current track when it went down) */
    uint8_t palette_page, palette_prev;   /* the colour chart's page (0: indexes 0-63, 1: 64-127) and the mode Session came from */
    uint8_t sess_prev;                 /* the mode the Session page came from */
    uint8_t sess_down;                 /* Session is down since sess_down_ms, and has not opened the chart yet */
    uint8_t dn2_present;               /* jlapp_set_dn2: 0 = no Digitone, the Launchpad dark */
    uint8_t mix_writes;                /* the Digitone takes MIXER SET / MUTE SET (not refused by a build without them) */
    uint8_t msg_new;
    uint8_t recent_head;
    uint8_t record_ok;                 /* the Digitone has RECORD (not refused by a build without it) */
    uint8_t record_on;                 /* the Record button is lit: armed or recording (the Digitone's LIVE STATUS, or the press until it answers) */
    uint8_t record_hold;               /* a press at record_ms: LIVE STATUS is not taken for JLAPP_RECORD_HOLD_MS */
    uint8_t lanes;                     /* the parts and lanes layout (jlapp_set_lane_layout; jank_lpunit.h JLN_PARTS ...): off unless the unit turns it on */
    uint8_t fixed_vel;                 /* fixed velocity (the Note page's pad 3, owner 2026-11-25): the pads' notes play at the track's own VEL, not the press */
    uint8_t no_vel;                    /* the Launchpad's pads send no velocity (Mini MK3, MK2: always 127): fixed velocity whatever fixed_vel says */
    uint8_t dn2_seen;                  /* the Digitone's scale has been read since live control came up */
    uint8_t dn2_idx, dn2_root, dn2_has_root;   /* ... and what it said last: only a CHANGE of it is taken, so a scale chosen here is not undone by an unchanged reading */
#if JLAPP_HAS_DN2
    uint8_t pat_reads_ok, pat_cue_ok;  /* the Digitone takes PATTERNS / PATTERN (not refused) */
    uint8_t chain_ok, live7;           /* ... CHAIN (not refused); its LIVE STATUS is protocol 7 (the patterns and the transport come with it) */
#endif
    uint16_t track_held;               /* a bit for each track pad that is down */
    const struct jln_scale *scale;
#if JLAPP_UNIT_RT
    const struct jlunit *unit;         /* the unit this one drives (jank_lpunit.h) */
#endif
    uint32_t now_ms, select_ms, hold_ms, why_ms;
    uint32_t sess_down_ms;
    uint32_t note_down_ms;
    uint32_t tick16;                   /* the session's beat, in sixteenth notes */
    uint32_t record_ms;
#if JLAPP_RECHOLD
    uint8_t rh_state;                  /* Record held (JLAPP_RECHOLD): enum jlapp_rh */
    uint8_t rh_prev;                   /* record_on before the press */
    uint8_t rh_track, rh_bar;          /* the track the ring began on; the bar's steps shown last */
    uint32_t rh_ms, rh_t1;             /* the press; the ring's start (or the clear's start) */
#if JLAPP_HAS_RH_OWN
    uint8_t rh_pages, rh_seen;         /* the pages the track has; the pages read in (bit p) */
    uint8_t rh_cursor, rh_sent;        /* the next step to clear; how many clears have gone */
    uint8_t rh_busy_seen;              /* the Digitone's count of STEP refusals taken into account (low 8 bits) */
    uint32_t rh_chunk_ms;
    uint8_t rh_trig[JLST_PAGES * 2u];  /* a bit for each step of the track that holds a trig, as its pages said */
#endif
#endif
    uint32_t record_busy_seen;         /* the Digitone's count of "GRID / STEP RECORDING is on" refusals already said */
    char msg[JLAPP_MSG_MAX];
#if JLAPP_UNIT_RT
    struct jlcl clips;                 /* the Session page of a clips unit (the patterns one's: sess) */
#elif JLAPP_CLIPS
    struct jlcl sess;                  /* the Session page: the unit's clips */
#endif
#if JLAPP_HAS_DN2
    struct jltr tr;                    /* who starts and stops: the Digitone or Jank (jank_lptrans.h; another unit: its own transport) */
    struct jlss sess;                  /* the Session page: the Digitone's patterns */
#endif
    struct jlapp_held held[JLAPP_PADS];
    struct jlapp_recent recent[JLAPP_RECENT];
    struct jlmx mix;
    struct jlst step;
};

/* `scale` is one of jank_lpscales.h's (the page marks it) or any other; run time (JLAPP_UNIT_RT): one of the unit's list, and the unit it drives for good */
#if JLAPP_UNIT_RT
void jlapp_init(struct jlapp *a, const struct jlunit *unit, const struct jln_scale *scale);
#else
void jlapp_init(struct jlapp *a, const struct jln_scale *scale);
#endif

/* the clock the select overlay and the push lights run on: call before the other calls with the current time (a wrap of the 32 bits is fine). Session held for
 * JLAPP_SESSION_HOLD_MS opens the colour chart here (with its message): call it often while the Launchpad is up */
void jlapp_tick(struct jlapp *a, uint32_t now_ms);

/* what live control is: `state` an enum jdl_state, `play_ok` PLAY has not been refused, `read_ok` the active track can be read (jdl_can_read_track). Live
 * and PLAY there: a press plays; live: the lights come from the push, FOLLOW can run */
void jlapp_set_live(struct jlapp *a, int state, int play_ok, int read_ok);

/* The Digitone's scale (owner 2026-11-24: synced both ways; jdl_take_scale): the first reading after live control came up, and then every CHANGE of its reading, becomes the
 * Launchpad's scale (and, when the Digitone says it, the root = the key); the scale page shows the page that holds it. A reading that has not changed leaves what the
 * Launchpad chose alone (a Digitone that refuses SCALE SET keeps its own and the Launchpad its own, until the Digitone changes). The other way round: a scale, key,
 * relative-scale or fifths press on the scale page comes out as JLAPP_ACT_SCALE. `idx` is 0..35; `has_root` 0 below protocol 5. */
void jlapp_on_dn2_scale(struct jlapp *a, unsigned idx, int has_root, unsigned root);

/* the Session button that is down was used for something else (the unit switch, jank_lpswitch.h): its release opens no Session page and no colour chart; a chart it already
 * opened closes, the mode it came from is back */
void jlapp_session_cancel(struct jlapp *a);

/* a Launchpad pad or button; what it asks of the Digitone comes out as acts, at most `max` (one per event); returns how many. A pad press that finds no
 * room (max 0) changes nothing */
size_t jlapp_on_lpx_acts(struct jlapp *a, const struct jlx_ev *ev, struct jlapp_act *out, size_t max);

/* the notes the Digitone pushed (jdl_input): they light for JLAPP_PUSH_LIGHT_MS */
void jlapp_on_push(struct jlapp *a, const struct jdl_note *notes, size_t n);
/* ms until the next pushed-note light (or the step playhead's) ends, 0 when none: the firmware sleeps no longer than this, so a light ends when it should */
uint32_t jlapp_next_light_ms(const struct jlapp *a, uint32_t now_ms);

/* FOLLOW is on: the Digitone's active track (jdl_take_active). The Launchpad's current track becomes it, shown on the bottom pads, unless the Launchpad chose
 * a track in the last JLAPP_FOLLOW_HOLD_MS */
void jlapp_on_active_track(struct jlapp *a, unsigned track);
/* 1 while FOLLOW is on and can run: the firmware then asks the Digitone for its active track every JLAPP_FOLLOW_MS (jdl_track_read) */
int jlapp_following(const struct jlapp *a);

/* the clock runs (the step modes' lower quadrant then only selects instead of playing; the start / stop scene button lights) */
void jlapp_set_transport(struct jlapp *a, int playing);
/* the session's beat in sixteenth notes (beat x 4), `known` 0 outside a session: the step modes' playhead runs on it while the transport runs (jank_lpstep.h) */
void jlapp_set_beat(struct jlapp *a, int known, uint32_t tick16);
/* a real-time byte (Start / Continue / Stop / clock) from the Digitone's USB MIDI: the playhead follows its own transport while its clock ticks (jank_lpstep.h) */
#if JLAPP_HAS_DN2                      /* (jank's: another unit's playhead runs on jlapp_set_beat) */
void jlapp_on_dn2_rt(struct jlapp *a, uint8_t byte);
#endif
/* The mixer screen (jank_lpmix.h): jlapp_mixer_wanted is 1 while it is on and live control is up (the firmware reads MIXER every JLMX_READ_MS then); jlapp_on_mixer takes the
 * Digitone's answer (jdl_take_mixer); jlapp_set_mixer_writes says whether MIXER SET / MUTE SET are taken (jdl.mix_set_ok): when not, a press says MIXER READ ONLY */
int jlapp_mixer_wanted(const struct jlapp *a);
void jlapp_on_mixer(struct jlapp *a, const struct jdl_mixer *m);
void jlapp_set_mixer_writes(struct jlapp *a, int ok);
/* The parts and lanes layout (the FM-1; the User, 2026-11-29): default OFF, then everything is as the Digitone's. On: the unit's tracks are JLN_PARTS parts, the drum track and its lanes (jank_lpunit.h:
 * tracks 0..2, 3 and 4..13). The drum step mode's left quadrant is the lanes alone (the top row dark, no part pads: the arrows choose a part; YELLOW, GREEN the one
 * shown, RED one that sounds; the lowest lane bottom left, reading left to right then upward; 10 lanes, 2 pads spare): a lane pad selects the lane track (the steps then show and edit that lane) and plays
 * it as the drum pads did. Note mode on the drum track lights only those lanes (everything else dark, inert), and a track change paints no select overlay. The melodic step mode shows the same quadrant instead of its keyboard while the current track is the drum track or a lane. Track switching
 * (left / right, Note mode's track pads, the scale page's track rows) is limited to the 4 tracks (JLAPP_NOTE_TRACKS): 3 parts LIGHT_BLUE, the drum track YELLOW (the one chosen bright, the others a third).
 * The quadrant's pads also play while the transport runs when the Record button is lit (the notes are recorded by the unit). */
void jlapp_set_lane_layout(struct jlapp *a, int on);
/* the Digitone is attached (1) or not (0; owner 2026-11-25: "when DN2 is disconnected, LP should be black"): without it every light of the Launchpad is off.
 * jlapp_init starts with 1; the firmware sets 0 at the start and follows the Digitone's attach / detach */
void jlapp_set_dn2(struct jlapp *a, int present);
/* the mixer's slow faders (jank_lpmix.h): the MIXER SET writes due now (call it often, after jlapp_tick: a slide moves every JLMX_SLIDE_TICK_MS); how many filled in out.
 * Without live control or the Digitone's mixer writes the slides end */
size_t jlapp_pump_acts(struct jlapp *a, struct jlapp_act *out, size_t max);
/* The Digitone's record state, as the firmware last knows it (jdl: record_ok, st.rec_valid / rec_bits, record_busy): the Record button's light follows the armed / recording bits
 * (when the Digitone sends them: protocol 6), a refusal count that grew says GRID / STEP REC IS ON and puts the light back, and a Digitone that has no RECORD darkens the button
 * (it says RECORD: DN2 TOO OLD once) */
#if JLAPP_RECORD                       /* (a unit without Record, jank_lpunit.h, has nothing to tell) */
void jlapp_set_record(struct jlapp *a, int ok, int bits_valid, uint8_t bits, uint32_t busy_count);
#endif
#if JLAPP_HAS_CLIPS
/* The clips page's news (jank_lpclips.h): every track's playing and queued slot and the slots that hold a pattern, and the scenes stored (bit n: scene n). The page shows
 * only this: call it whenever the clips change, right after a JLAPP_ACT_CLIP or SCENE was applied too */
void jlapp_on_clips(struct jlapp *a, const struct jlcl_track t[JLCL_TRACKS], uint32_t scenes);
#endif
#if JLAPP_HAS_DN2
/* The Session page (jank_lpsess.h). jlapp_session_due: the next read to send now (1 and *r filled; call again until 0), only while the page is shown and live control is up;
 * jlapp_on_patterns / jlapp_on_pattern take the Digitone's answers (jdl_take_patterns / jdl_take_pattern); jlapp_set_patterns says whether PATTERNS and PATTERN are taken
 * (jdl.patterns_ok, jdl.pattern_ok): a Digitone that refuses PATTERN says PATTERN: DN2 TOO OLD (then at each press) and its pads send nothing */
int jlapp_session_due(struct jlapp *a, struct jlss_req *r);
void jlapp_on_patterns(struct jlapp *a, const struct jdl_patterns *p);
void jlapp_on_pattern(struct jlapp *a, const struct jdl_pattern *p);
void jlapp_set_patterns(struct jlapp *a, int reads_ok, int cue_ok);
/* The Digitone's stage 8 (jank_lptrans.h, jank_lpsess.h): jlapp_set_peers: Link (or Jank radio) peers are there (Link leads); jlapp_set_stage8: TRANSPORT and CHAIN are taken (a
 * refusal says TRANSP: DN2 TOO OLD / CHAIN: DN2 TOO OLD once); jlapp_on_dn2_transport: TRANSPORT's answer; jlapp_on_live7: a protocol-7 status (the transport, the playing and
 * next patterns, the chain count). Both return what Jank's own session must do (1 start, 0 stop, JLTR_NO_REQUEST nothing): only while Link leads and the Digitone's own keys
 * changed its transport. jlapp_on_chain: CHAIN's answer; jlapp_chain_list: the chain a JLAPP_ACT_CHAIN SET sends; jlapp_dn2_leads: no peers, and TRANSPORT is there */
void jlapp_set_peers(struct jlapp *a, int peers);
void jlapp_set_stage8(struct jlapp *a, int transport_ok, int chain_ok);
int jlapp_on_dn2_transport(struct jlapp *a, int state);
int jlapp_on_live7(struct jlapp *a, const struct jdl_live7 *s);
void jlapp_on_chain(struct jlapp *a, const struct jdl_chain *c);
const uint8_t *jlapp_chain_list(const struct jlapp *a, size_t *n);
int jlapp_dn2_leads(const struct jlapp *a);
#endif
/* the step modes: the pages of the current track to read now (and, while a Record hold fills its ring on the Digitone, every page of the track the clear needs) (pages[0..n), 0 outside the step modes), and a page the Digitone answered (jdl_take_page) */
size_t jlapp_step_wanted(const struct jlapp *a, uint8_t pages[JLST_WANT_MAX]);
void jlapp_on_page(struct jlapp *a, const struct jdl_page *pg);
/* 1 while a step mode lacks the pages it shows (the track or the page was just switched): the firmware reads at once instead of at its next tick */
/* The step modes' loop selector (jank_lpstep.h, blocks of 8 steps): jlapp_set_loop_unit says whether the unit can loop a range of steps (loop_ok: 0 until it says; the Digitone: LOOP, 68,
 * jdl.loop_ok), whether each drum track has its own loop (per_track: the unit's, never the Digitone's), and whether it can lengthen its clip (extend: the Digitone's LENGTH, 69, jdl.length_ok;
 * the FM-1's LEN) up to max_len steps (1..128; the Digitone 128, the FM-1 64): the pads beyond the clip up to that are pressable. jlapp_on_loop: the loop the unit reports for the shown
 * track in steps (len 0: none: the Digitone's STEPS, LIVE STATUS and LOOP answers, or the FM-1's sequencer each frame) */
/* The mute / solo masks (bit t = jank's track t), when a unit keeps them itself (the FM-1: every pass; the Digitone's come with the MIXER answers, jlapp_on_mixer, read while jlapp_masks_wanted) and the current
 * track's step division (JLAPP_GRID units: every pass, before each press: an enum jlapp_grid, JLAPP_GRID_OTHER for a division that is none of the four) */
void jlapp_set_masks(struct jlapp *a, uint32_t mute, uint32_t solo);
void jlapp_set_grid(struct jlapp *a, unsigned grid);
/* The Digitone's GRID SPEED (73, dn2-wishes lpcmd; written to its spec, untested on hardware). jlapp_set_grid_ok(ok) every pass (jdl.grid_ok): 0 leaves scene 3 dark and doing nothing. jlapp_on_grid: the answer
 * to a READ (track, grid = enum jlapp_grid or 255, mode 1 per-track / 0 one speed for the pattern): taken when it is the current track's; in per-pattern mode (stock's default) a press changes every track and the
 * message says so (GRID 1/8 ALL). jlapp_grid_due: 1 once when the firmware should read the current track's division (after a track switch in per-track mode, never in per-pattern mode, never periodic;
 * *track = it); the first read of a connection is jdl_probe_grid's, and each press is read back by the firmware a short time after its set */
void jlapp_set_grid_ok(struct jlapp *a, int ok);
void jlapp_on_grid(struct jlapp *a, uint8_t track, uint8_t grid, uint8_t mode);
int jlapp_grid_due(struct jlapp *a, uint8_t *track);
/* 1 in Note and the step modes while live control is up and the unit has Mute or Solo but no masks of its own: the firmware reads MIXER every JLMX_READ_MS then too, so the buttons know what to toggle and their lights are true */
int jlapp_masks_wanted(const struct jlapp *a);
/* a JLAPP_UNDO unit says, every pass, whether its undo / redo have a level (the buttons act only when they do) */
void jlapp_set_undo(struct jlapp *a, int can_undo, int can_redo);
void jlapp_set_loop_unit(struct jlapp *a, int loop_ok, int per_track, unsigned max_len, int extend);
/* The chord gesture (JLAPP_CHORD_STEP, jank_lpstep.h): whether the unit can add a note to a step's chord (STEP op 3; the FM-1 always, the Digitone: jdl.chord_ok). 0: a held step's key sets or clears the one note the page shows, a step with a chord says NO CHORD EDIT */
void jlapp_set_chord_add(struct jlapp *a, int ok);
/* every pass: how often the Digitone refused a chord op as a full chord (jdl.chord_full: a Digitone that has the ops answered 2); a count that grew says CHORD FULL (the pads showed the key as in, the next read corrects it) */
void jlapp_set_chord_refused(struct jlapp *a, uint32_t count);
/* The chord gesture's read of the held step's notes (the Digitone's STEP NOTES, 74, dn2-wishes lpcmd): jlapp_set_step_notes(ok) every pass (jdl.notes_ok; a unit that never calls it is never asked); jlapp_step_notes_due:
 * 1 once when the firmware is to send the read (*track, *step) now (at the start of a hold, and 80 ms after each key of it; never periodic), else 0; jlapp_on_step_notes: its answer */
void jlapp_set_step_notes(struct jlapp *a, int ok);
/* every pass: the unit can mute a step (JLAPP_STEP_MUTE; the Digitone's STEP MUTE, jdl.mute_ok); 0: Mute held + a step pad says NO STEP MUTE and writes nothing */
void jlapp_set_step_mute(struct jlapp *a, int ok);
#if JLAPP_HAS_DN2
/* every pass: the Digitone cues several tracks at once (jdl_cue_multi_ok; 0 once it has refused several: a build before its multi-track cue, the cue then moves from track to track; says ONE CUE AT A TIME then) */
void jlapp_set_cue_multi(struct jlapp *a, int ok);
#endif
int jlapp_step_notes_due(struct jlapp *a, uint8_t *track, uint8_t *step);
void jlapp_on_step_notes(struct jlapp *a, const struct jdl_step_notes *sn);
/* A unit that plays a loop right only when the loop's steps divide the pattern's length (after an extension) (the Digitone's page-set routine) declares it here (default 0: the loop is the unit's own and
 * contiguous, any range goes). A range that does not divide is refused: nothing is asked of the unit and the two pads pressed flash RED (jlst_loop_valid) */
void jlapp_set_loop_whole(struct jlapp *a, int whole);
void jlapp_on_loop(struct jlapp *a, uint8_t start, uint8_t len);
int jlapp_step_urgent(const struct jlapp *a);
int jlapp_step_stale(struct jlapp *a);   /* 1 once: a pushed note played on a step the page shows empty (set on the Digitone): read the pages now */

/* an end for every pad that is down (the Launchpad went away): acts, at most max; returns how many */
size_t jlapp_release_acts(struct jlapp *a, struct jlapp_act *out, size_t max);

/* a unit says every pass how often the Digitone has answered STEP with "queue full" (jdl.step_busy): a Record hold's clears in flight are sent again (JLAPP_RECHOLD) */
#if JLAPP_HAS_RH_OWN
void jlapp_set_step_busy(struct jlapp *a, uint32_t busy);
#endif

/* the message to show now, copied to out (cap bytes, NUL-terminated); returns its length, 0 if none. Takes it: the next call gives the next one */
size_t jlapp_take_message(struct jlapp *a, char *out, size_t cap);

/* what the Launchpad should show now */
void jlapp_frame(const struct jlapp *a, struct jlx_frame *f);
#endif
