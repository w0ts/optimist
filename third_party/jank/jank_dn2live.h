/* SPDX-License-Identifier: GPL-3.0-only */
/* Jank's side of the Digitone II's live control (docs/live-control.md in dn2-wishes, branches claude/live-ctl2 and claude/live-ctl4): the pads play and select
 * tracks by SysEx, independent of every MIDI channel setting and of the MIDI input stream, and the sequencer's notes come back by track for the lights.
 * Pure (the clock is passed in): it says what to send and when, and reads what comes back. Host-tested (tests/test_dn2live.c).
 *
 *   44 LIVE   sub 0 STATUS, 1 ON (what = 1: push the notes), 2 OFF       any live request within 10 s keeps live control on (the lease): jank asks at
 *                                                                        least every JDL_KEEPALIVE_MS
 *   49 TRACK  u8 track (0..15)                                           the active track, as [TRK]+[TRIG n] does
 *   53 PLAY   u8 track (0..15, 255 = the active one), u8 op, u8 note, u8 vel     op 0 note off, 1 note on (vel 0: the track's own), 2 the track's own default
 *                                                                        note on, 3 all notes off (track 255: every track); op 0 with note 255 ends the
 *                                                                        track's own default note (what op 2 started); PROPOSED by jank, accepted by
 *                                                                        the Digitone session (stage 4, not built yet): a Digitone without it answers status 2
 *   47 push   DN2 -> jank, unasked: u8 n, u16 lost, n x {track, step, note, velocity, length, flags}
 *   status    0 ok, 2 not understood (no live control in this build, or PLAY not there), 4 live control is off (the lease ran out), 7 REMOTE CONTROL is OFF
 * Needs REMOTE CONTROL ON (SETTINGS > SYSTEM > USB CONFIG). */
#ifndef JANK_DN2LIVE_H
#define JANK_DN2LIVE_H
#include <stddef.h>
#include <stdint.h>

#ifndef JDL_STAGE9
#define JDL_STAGE9 1                   /* stage 9 (jank_dn2live9.c: Jank's page on the Digitone, its keys, OPEN, LINK MODE) is built; 0: stubbed (below) */
#endif

#define JDL_CMD_LIVE 44u               /* sub 0 status, 1 on, 3 ERASE (a u16 mask of tracks: the Digitone deletes each step of those tracks just before it plays, on its own playhead, since its lp2) */
#define JDL_CMD_MIXER 45u              /* read the mixer: every track's VOL, PAN, sends and LEVEL, the mute and solo masks */
#define JDL_CMD_MIXER_SET 56u          /* set one value of one track (stage 6) */
#define JDL_CMD_MUTE_SET 57u           /* set the mute or the solo mask (stage 6) */
#define JDL_CMD_CUE_SET 76u            /* set the track cue (dn2-wishes branch claude/cue, protocol 14: written to its spec, NOT tested on a Digitone) */
#define JDL_CMD_RECORD 58u             /* u8 on: 0 off, 1 on, 255 read -> u8 on (stage 7, dn2-wishes 2026-11-24 measured format, NOT built there yet): the Digitone's own live record. On = what
                                        * [RECORD]+[PLAY] does but it does not start the sequencer (it only arms while stopped); off = what [PLAY] does during live record. Status 6 while GRID or
                                        * STEP RECORDING is on; 2 on a build without it. PLAY's notes are recorded as its keys' are (its quantise, PLAY's velocity, on the PLAYED track) */
#define JDL_REC_ARMED 1u               /* LIVE STATUS protocol 6, 73 bytes, byte 72: bit 0 armed, bit 1 recording (the REC LED), bit 2 quantised, bit 3 GRID, bit 4 STEP */
#define JDL_REC_RECORDING 2u
#define JDL_REC_GRID 8u
#define JDL_REC_STEP 16u
#define JDL_REC_BYTE 72u               /* its index in the LIVE STATUS data: it needs protocol >= 6 and 73 bytes */
enum jdl_mix_param { JDL_MIX_VOL = 0, JDL_MIX_PAN = 1, JDL_MIX_DEL = 2, JDL_MIX_REV = 3, JDL_MIX_CHR = 4, JDL_MIX_LEVEL = 5 };
#define JDL_CMD_SCALE 50u              /* read the scale (and, from protocol 5, the root) a track plays */
#define JDL_CMD_SCALE_SET 55u          /* set it (stage 6) */
#define JDL_SCALES 36u
#define JDL_ROOT_UNCHANGED 255u
#define JDL_CMD_STEPS 46u              /* read a page of 16 steps of a track */
#define JDL_CMD_STEP 48u               /* set / clear a trig, set its note */
#define JDL_CMD_GRID 73u               /* a track's step division: u8 track = read; u8 track, u8 grid (0 1/4 .. 3 1/32) = set -> u8 track, u8 grid (255 other), u8 speed index, u8 mode (dn2-wishes claude/lpcmd, written to its spec, NOT tried on a Digitone) */
#define JDL_CMD_STEP_MUTE 75u          /* mute / unmute one step: u8 track, u8 step, u8 mute (1 muted, 0 on) -> STEP's reply (dn2-wishes claude/lpcmd, written to its spec, NOT tried on a Digitone) */
#define JDL_CMD_STEP_NOTES 74u         /* read all of a step's notes (dn2-wishes claude/lpcmd, written to its spec, NOT tried on a Digitone) */
#define JDL_CMD_TRACK 49u
#define JDL_CMD_MESSAGE 54u            /* u8 duration (100 ms units, 0 = 1 s), then 1..20 characters 0x20..0x7e: a box over the Digitone's page (stage 5) */
#define JDL_MSG_MAX 20u
#define JDL_CMD_DEBUG_LOG 100u         /* 1..40 bytes, a format byte first: a line in the Digitone's debug log (RAM, its ms time added; dn2-wishes rc8 on)
                                          -> u32 entry, u32 lines dropped; status 2: no bytes, more than 40, or a build without it (every build before rc8).
                                          NEVER 77: on the Digitone's link 77 is MOVE, a sample move (rc7 took jank's lines as MOVE, 2026-12-11) */
#define JDL_DEBUG_MAX 40u
#define JDL_DEBUG_SX_MAX (6u + (3u + JDL_DEBUG_MAX) + (3u + JDL_DEBUG_MAX + 6u) / 7u + 1u)   /* 57: the longest DEBUG LOG SysEx */
#define JDL_CMD_PLAY 53u             /* not 50: the Digitone's stage 4 uses 50 SCALE, 51 PATTERNS, 52 SONG (renumbered 2026-11-24 at its request); MESSAGE will be 54 */
#define JDL_CMD_PUSH 47u               /* the push's command number (its cmd byte on the wire is 0xAF) */
#define JDL_NOTES_MAX 16u              /* notes in one push */

#define JDL_KEEPALIVE_MS 4000u         /* a live request at least this often while live (the lease is 10 s) */
#define JDL_REASK_MS 20u               /* LIVE ON after a "not live" answer: this long the first time, doubling up to JDL_ASK_MS (no other request waits for it) */
#define JDL_ASK_MS 1000u               /* LIVE ON again this often while nothing answers */
#define JDL_IDLE_ASK_MS 5000u          /* ... and this often once the Digitone has said REMOTE CONTROL is off, or that it has no live control */

enum jdl_state {
    JDL_DOWN,                          /* nothing asked yet */
    JDL_ASKING,                        /* LIVE ON sent, no answer yet (or the lease ran out) */
    JDL_LIVE,                          /* live control is on */
    JDL_REMOTE_OFF,                    /* the Digitone answered 7: REMOTE CONTROL is off */
    JDL_NO_LIVE                        /* the Digitone answered 2 to LIVE: a build without live control */
};

enum jdl_play_op { JDL_PLAY_OFF = 0, JDL_PLAY_ON = 1, JDL_PLAY_DEFAULT = 2, JDL_PLAY_ALL_OFF = 3 };

struct jdl_note {
    uint8_t track, step, note, vel, length, flags;
};

/* One page of a track's steps (STEPS, 46: `u8 track (0..15, 255 active), u8 page` -> `u8 track, u8 page, u8 pages, u8 length, u8 playing step (not trusted: wrong on
 * 1.12), u8 playing, u8 active track, u8 pattern index`, then 16 x `{u16 trig flags, u8 note, u8 vel, u8 len, u8 notes}`): trig = flags bit 0; note / vel / len the
 * step's first note entry or the track's own (len is stock's length code, 14 = 1 step ... 127 INF, not converted here). STEP (48: `u8 track, u8 step, u8 op, u8 note,
 * u8 vel, u8 len`): op 0 clear, 1 set a trig (the track's default entry), 2 set a note (places the trig if none); vel 1..127 or 255 (the track's), len 0..127 or 255.
 * Status 2 (bad arguments, or not understood) and 5 (16 writes already waiting) refuse that one request and change nothing else. */
#define JDL_PAGE_STEPS 16u
/* JDL_STEP_ADD (3) and JDL_STEP_REMOVE (4): add `note` to the step's chord (the trig placed if there is none; a note already in it is left, status 0; a full chord, 8 entries, is refused with
 * status 2), and take `note` out of it (removing the last one is stock's trig removal; a note not in it, or a step with no trig: nothing, status 0). The Digitone has them only in the dn2-wishes
 * branch claude/lpcmd (2026-11-30: written to its spec, emulator-tested there, NOT tried on a real Digitone, not merged): a build without them answers status 2 and jdl.chord_ok goes 0 (a status 2 of
 * a Digitone that has them is a full chord: jdl.lpcmd says which, below). The FM-1 has both. */
enum jdl_step_op { JDL_STEP_CLEAR = 0, JDL_STEP_TRIG = 1, JDL_STEP_NOTE = 2, JDL_STEP_ADD = 3, JDL_STEP_REMOVE = 4 };
#ifndef JDL_CHORD_NOTES
#define JDL_CHORD_NOTES 8u             /* the notes of a step's chord a page can list (jdl_step.chord): the Digitone's 8; the FM-1 builds with -DJDL_CHORD_NOTES=4u (its step_t holds 4) */
#endif
struct jdl_step {
    uint8_t trig, note, vel, len, notes;
    uint8_t muted;                     /* the step's trig is muted (the FM-1's own; the Digitone's STEPS flags bit 2, `(flags & 4)`) */
    uint8_t listed;                    /* the unit lists the step's notes: chord[0 .. min(notes, JDL_CHORD_NOTES)) (the FM-1); 0 (the Digitone's page: one note and a count): only `note` is known */
    uint8_t chord[JDL_CHORD_NOTES];
};
/* GRID SPEED's answer (73, below): the track, its division (0 1/4 .. 3 1/32, 255 another speed), the speed index (0..6), the mode (1 per-track speeds, 0 one speed for the pattern) */
struct jdl_grid {
    uint8_t track, grid, speed, mode;
};
/* STEP NOTES (74, dn2-wishes claude/lpcmd; written to its spec, NOT tried on a Digitone): request `u8 track (0..15), u8 step (0..127)` -> `u8 track, u8 step, u8 n (0..8)`, then n x `{u8 note, u8 vel, u8 len}`;
 * the first is the step's main note, vel / len 255 are the track's, n 0 a step with no trig. Needs only REMOTE CONTROL on (status 7 otherwise); status 2 for a bad argument, and for a build without it:
 * jdl.notes_ok goes 0 and (while the Digitone is not known to have the lpcmd commands) so does jdl.chord_ok. Read once when a step is held in the chord gesture, and after each write of the hold */
struct jdl_step_notes {
    uint8_t track, step;
    uint8_t n;                         /* the notes the Digitone has in the step, 0..8 */
    uint8_t note[JDL_CHORD_NOTES], vel[JDL_CHORD_NOTES], len[JDL_CHORD_NOTES];   /* the first min(n, JDL_CHORD_NOTES) of them */
};
struct jdl_page {
    uint8_t track, page, pages, length;
    uint8_t loop_mask;                 /* the pages in the loop (JDL_CMD_PAGES' mask); 0: none, or an old Digitone that sends no mask (read as v1 did; the loop shown is loop_start / loop_len) */
    uint8_t loop_start, loop_len;      /* the loop in steps (STEPS bytes 105 / 106; JDL_STEPS_LOOP_BYTES); len 0: none, or a build that sends no loop (104 / 105 bytes) */
    struct jdl_step step[JDL_PAGE_STEPS];
};

/* LIVE STATUS data (the reply to every LIVE request, 31 bytes, docs/live-control.md in dn2-wishes): u8 protocol, u8 push on (the `what` bits), u8 seconds of lease
 * left, u8 ring size, u8 most notes a push, then u32 notes made (queued by the sequencer hook), u32 sent, u32 lost, u32 dropped, u32 push messages sent, u32 passes a
 * push waited for room in USB's ring, u16 the next push's sequence number; all numbers big-endian (the doc's rule for the channel) */
#define JDL_STATUS_BYTES 31u
/* Protocol 7 (the Digitone's stage 8, PROVISIONAL layout: final only after its lp8 build passes): the 73 bytes of protocol 6 unchanged, then u8 transport state (enum
 * jdl_transport_state), u8 playing pattern, u8 next pattern (255 = the same), u8 pattern mode, u16 chain count, u16 chain position (0xFFFF cued), then u32 writes applied, u32
 * writes refused. Read when protocol >= 7 and the answer is long enough (the counters only when they are there); protocols 5 and 6 read as before */
#define JDL_P7_BYTE 73u
#define JDL_P7_BYTES 81u               /* through the chain position */
#define JDL_P7_COUNTERS_BYTES 89u
struct jdl_live7 {
    uint8_t transport, playing, next, mode;
    uint16_t chain_count, chain_pos;
    uint8_t loop_valid, loop_mask;     /* the loop mask came (JDL_LOOP_BYTE) */
    uint8_t loop_start, loop_len;      /* protocol 10: the loop in steps (JDL_LOOP_START_BYTE, JDL_LOOP_LEN_BYTE; 0, 0 when the answer is shorter than JDL_LOOP2_STATUS_BYTES) */
    uint8_t p11_valid;                 /* protocol >= 11 and the answer has JDL_P11_STATUS_BYTES (124): the change signals below came */
    uint8_t edit, active_trk, mix, loopc, pat;   /* bytes 119..123: edit counter, active track 0..15, mute/solo counter, loop/length counter, UI pattern (255 none) */
    uint8_t p12_valid;                 /* protocol >= 12 and the answer has JDL_P12_STATUS_BYTES (125): the mixer counter came */
    uint8_t fad;                       /* byte 124: the mixer / fader counter (VOL, PAN, DEL, REV, CHR, LEVEL of any track), u8, wraps */
    uint8_t p14_valid;                 /* protocol >= 14 and the answer has JDL_P14_STATUS_BYTES (128): the track cue came */
    uint8_t cue_active;                /* byte 125: the Digitone's cue mode is on (FUNC click-and-a-half held on its panel) */
    uint8_t cue_mode;                  /* byte 126: enum jdl_cue_mode */
    uint16_t cue_mask;                 /* bytes 127..128, big-endian: the cued tracks (one bit before the multi-track cue, several since) */
    uint8_t cue_vol, cue_bal;          /* bytes 129, 130 (0..127): knob A, the headphone volume (only reported: for the DAC), knob B, the balance of the cue against the main */
    uint8_t cue_ack;                   /* this copy came from CUE SET's answer (the state after the write), not from a status */
    uint8_t counters;                  /* the two counters below came */
    uint32_t applied, refused;
};
struct jdl_status {
    uint8_t valid, proto, push, lease;
    uint32_t made, sent, lost, dropped, msgs, waited;
    uint8_t rec_valid, rec_bits;       /* protocol >= 6: the record byte (JDL_REC_*) */
    uint8_t p7_valid;                  /* protocol >= 7: p7 holds the last answer's */
    struct jdl_live7 p7;
};

/* TRANSPORT (61, the Digitone's stage 8, PROVISIONAL): `u8 op` 0 STOP (its [STOP] key), 1 PLAY (start, or continue when paused; nothing when playing), 2 PAUSE, 255 read ->
 * `u8 state` (0 stopped, 1 playing, 2 paused). It runs the Digitone's own key code. A build without it answers status 2 once; none is sent after that until jdl_init */
#define JDL_CMD_TRANSPORT 61u
enum jdl_transport_op { JDL_TR_STOP = 0, JDL_TR_PLAY = 1, JDL_TR_PAUSE = 2, JDL_TR_READ = 255 };
enum jdl_transport_state { JDL_TR_STOPPED = 0, JDL_TR_PLAYING = 1, JDL_TR_PAUSED = 2 };
/* With protocol 7 the LIVE STATUS is asked this often instead of JDL_KEEPALIVE_MS: it carries the transport and the patterns (not measured: what it costs the Digitone) */
#define JDL_STATUS_FAST_MS 250u

/* The mixer (MIXER, 45, no arguments -> 106 bytes: u32 mute mask (bit t = track t+1), u32 solo mask, u8 active track, u8 16, then 16 x {VOL, PAN, DEL send, REV send, CHR
 * send, LEVEL}, each 0..127; PAN 64 is the centre; LEVEL is real from the Digitone's stage 4). A read only: writing needs the Digitone's stage 6. */
#define JDL_TRACKS 16u
struct jdl_mix_track {
    uint8_t vol, pan, del, rev, chr, level;
};
struct jdl_mixer {
    uint32_t mute, solo;               /* bit t: track t + 1 */
    uint8_t active;                    /* the Digitone's active track, 0..15 */
    struct jdl_mix_track t[JDL_TRACKS];
};

/* The scale of the active track (SCALE, 50: `u8 track (255 active), u8 first name, u8 kind` -> `u8 track, u8 scale 0..35 (0 Chromatic), u8 per-track flag, u8 36, u8 first, u8 n`,
 * then (protocol >= 5) `u8 root 0..11, u8 key mode`, then n names; Jank asks with first = 35, kind = 1 so that one short name follows and reads only the header). SCALE SET
 * (55: `u8 track (255 active), u8 scale 0..35, u8 root 0..11 or 255 (unchanged)` -> `u8 track, u8 scale, u8 root`) writes it at the Digitone's next UI pass (stage 6; status 2
 * on older builds). */
struct jdl_scale {
    uint8_t track, index, per_track;   /* the track asked, its scale, the Digitone keeps a scale per track */
    uint8_t has_root, root, key_mode;  /* root and key mode: only from protocol 5 */
};

/* The patterns (the Session page). PATTERNS (51, the Digitone's stage 4, works today): `u8 bank (0..7, 255 = the playing pattern's bank)` -> `u8 bank, u8 playing pattern
 * (0..127), u16 mask` (bit k: pattern 16 x bank + k holds a trig; big-endian); status 2: bank over 7 (or a build without it). It costs the Digitone up to about 0.8 ms per
 * bank in its MIDI task. PATTERN (60, PROVISIONAL: asked of the Digitone's developers 2026-11-25, not built there; Jank sends it as RECORD was sent before the Digitone had
 * it; stage 8's provisional format): `u8 pattern 0..127, u8 how (0 cue: switch at the playing pattern's end, 1 jump, 255 read)` -> `u8 playing, u8 next (255 = the same),
 * u8 mode, u8 running, u8 jump armed`; a build without it answers status 2 once and no more are sent until live control is asked for afresh (jdl_init). Never a MIDI Program
 * Change (owner: "sysex").
 * CHAIN (59, stage 8, PROVISIONAL): `u8 op` 0 SET `u8 n (2..64), n x pattern` (stock's PTN + held TRIG chain; it loops), 1 CLEAR, 255 READ `u8 first` -> `u8 mode, u16 count,
 * u16 position (0xFFFF cued), u8 first, u8 k, k x pattern`. Status 2 (a build without it: stops it as PATTERN's), 5 (queue full: that request), 4 / 7 (live control's). A MIDI
 * Program Change cancels a chain. */
#define JDL_CMD_PATTERNS 51u
#define JDL_CMD_PATTERN 60u
#define JDL_BANKS 8u                   /* A..H, 16 patterns each */
#define JDL_BANK_PATTERNS 16u
#define JDL_PATTERNS 128u
#define JDL_BANK_PLAYING 255u          /* PATTERNS: the bank of the playing pattern */
#define JDL_NO_PATTERN 255u            /* PATTERN: nothing cued */
enum jdl_pattern_how { JDL_PATTERN_CUE = 0, JDL_PATTERN_JUMP = 1, JDL_PATTERN_READ = 255 };
struct jdl_patterns {
    uint8_t bank, playing;             /* the bank read (0..7), the playing pattern (0..127) */
    uint16_t mask;                     /* bit k: pattern 16 x bank + k holds a trig */
};
struct jdl_pattern {
    uint8_t playing, next;             /* the playing pattern, the next one (JDL_NO_PATTERN: the same, nothing cued) */
    uint8_t mode, running, armed;      /* PATTERN's other bytes (0 when the answer is shorter) */
};
#define JDL_CMD_CHAIN 59u
#define JDL_CHAIN_MIN 2u
#define JDL_CHAIN_MAX 64u
enum jdl_chain_op { JDL_CHAIN_SET = 0, JDL_CHAIN_CLEAR = 1, JDL_CHAIN_READ = 255 };
#define JDL_CHAIN_HEAD 7u              /* mode, count, position, first, k */
struct jdl_chain {
    uint8_t mode, first, k;            /* this answer holds the chain's patterns first .. first + k - 1 */
    uint16_t count, pos;
    uint8_t member[JDL_PATTERNS / 8u]; /* bit p: pattern p is among those k */
};

/* Stage 9 (dn2-wishes lp9, built and passing its emulator, not on the hardware yet; owner 2026-11-25): Jank's own menu on the Digitone's screen, driven by its keys
 * (core/jank_oled_text.h, core/jank_dn2menu.h), and LINK MODE: while Link leads, the Digitone's PLAY / STOP ask Jank to start / stop the session.
 *   62 JANK PAGE   host -> DN2: u8 flags (bit 0 CLOSE, bit 1 line 0 is a title), u8 sel (255 none), u8 cursor column of line sel (255 none: the row is inverted;
 *                  set: only that cell), u8 n (0..7), n x {u8 length byte (below), the characters 0x20..0x7e}. At most 228 bytes; no data back
 *   63 JANK KEY    push 0xBF: u8 n (1..8), n x {u8 kind (1 down, 2 up, 3 turn), u8 code, s8 delta}. Repeats are not sent: Jank repeats
 *   64 JANK OPEN   push 0xC0 (and the reply to a request 64): u8 open, u8 reason (0 the menu, 1 a key, 2 the host's CLOSE, 3 lease lost, 4 a dialog or the screen
 *                  saver), u16 pages drawn. Pushed again every second while open until a page arrives; when live control comes back, open 1 reason 3
 *   65 LINK MODE   host -> DN2: u8 op: 0 OFF, 1 ON, 2 PENDING u16 ms (to the bar line) + u8 request id (answers a start: the Digitone blinks), 3 CANCEL (ends a pending
 *                  request), 4 ACK u8 request id (answers a stop), 255 READ -> u8 on, u8 pending, u8 transport state
 *   66 LINK REQUEST push 0xC2: u8 op (0 stop, 1 start; 2 pause is not used: owner, stop), u8 flags (JDL_LR_*), u8 state, u8 request id. Pushed again once after
 *                  500 ms when not answered. Always answered (PENDING or ACK)
 * All pushes share one sequence counter (LIVE STATUS bytes 29..30). A build without stage 9 answers 62 / 64 / 65 with status 2 once: none is sent after that
 * until jdl_init. */
#define JDL_CMD_JANK_PAGE 62u
#define JDL_CMD_JANK_KEY 63u
#define JDL_CMD_JANK_OPEN 64u
#define JDL_CMD_LINK_MODE 65u
#define JDL_CMD_LINK_REQUEST 66u
/* PAGES (67, the loop selector, the owner 2026-11-29; PROVISIONAL: dn2-wishes builds it, docs/design/live-control/live-control.md): request `u8 mask`, reply `u8 mask`. Bit i of the
 * mask is page i + 1 (16 steps each); the Digitone loops the pages with a bit set (its own page set, one for the whole pattern: stock keeps one for each pattern, so the loop is
 * never per track); 0 = every page (no loop). The reply echoes the mask asked (not a read-back: the mask in force comes from STEPS / LIVE STATUS). The mask also comes back in STEPS (one byte AFTER the 8 header bytes and the 16 steps: byte 104,
 * a new trailing byte, so the old layout is untouched) and in LIVE STATUS (protocol 9: 117 bytes, the mask is the LAST byte, 116; an answer under 117 bytes has none). A build without the byte sends
 * a shorter answer: the mask reads as 0. A build without PAGES answers 67 with status 2 once: none is sent after that until jdl_init (a loop the pads ask for is then not made). */
#define JDL_CMD_PAGES 67u
#define JDL_PAGES_MASK_MAX 0xFFu       /* a full u8: 8 pages (bits 0..7); the mask is kept as the unit reports it, jank draws only the pages it knows */
#define JDL_LOOP_BYTE 116u             /* LIVE STATUS protocol 9: the loop mask, the last byte, valid when the answer has JDL_LOOP_STATUS_BYTES (117) bytes */
#define JDL_LOOP_STATUS_BYTES 117u
/* LOOP (68, the loop selector v2, the User 2026-11-29; PROVISIONAL: dn2-wishes builds it to exactly these bytes): request `u8 start_step, u8 len_steps` (start 0..127, len 1..128; len 0 = clear the loop, every step plays),
 * reply `u8 start_step, u8 len_steps` (an echo; the loop in force is read back from STEPS / LIVE STATUS). Pattern-wide (all tracks), as PAGES. STEPS then has 107 bytes (byte 105 the loop's start step, 106 its
 * length in steps, 0 = none; byte 104 stays the page mask) and LIVE STATUS is protocol 10, 119 bytes (byte 117 start, 118 length; byte 116 stays the mask). A build with the older 104 / 105 byte STEPS or
 * 116 / 117 byte status has no loop in steps: read as none. A build without LOOP answers status 2 once: none is sent after that until jdl_init (the pads then only move the view).
 * LENGTH (69): request `u8 track, u8 steps` (track 255 = the pattern's length, every track; 0..15 = one track, in per-track mode; steps 1..128), reply the same echo. The new steps are empty. Status 2 bad
 * argument (or no LENGTH: once, then none), 4 live control off, 5 busy, as LOOP. */
#define JDL_CMD_LOOP 68u
#define JDL_CMD_LENGTH 69u
#define JDL_LENGTH_ALL 255u
#define JDL_STEPS_MAX 128u             /* the longest pattern: 8 pages of 16 */
#define JDL_LOOP_START_BYTE 117u       /* LIVE STATUS protocol 10 */
#define JDL_LOOP_LEN_BYTE 118u
#define JDL_LOOP2_STATUS_BYTES 119u
#define JDL_P11_STATUS_BYTES 124u      /* LIVE STATUS protocol 11: the change signals, bytes 119..123 */
#define JDL_P12_STATUS_BYTES 125u      /* LIVE STATUS protocol 12: the mixer counter, byte 124 */
#define JDL_P14_STATUS_BYTES 131u      /* LIVE STATUS protocol 14 (dn2-wishes claude/cue): the cue, bytes 125..130 */
#define JDL_CUE_ACTIVE_BYTE 125u       /* 1 while the Digitone's cue mode is on */
#define JDL_CUE_MODE_BYTE 126u         /* 0 off, 1 dim, 2 bright; then u16 big-endian: the cued track's bit (bit t = track t + 1), 0 when off; then knob A (129) and knob B (130) */
enum jdl_cue_mode { JDL_CUE_OFF = 0, JDL_CUE_DIM = 1, JDL_CUE_BRIGHT = 2 };
#define JDL_FAD_BYTE 124u
#define JDL_EDIT_BYTE 119u
#define JDL_ACTIVE_BYTE 120u
#define JDL_MIXC_BYTE 121u
#define JDL_LOOPC_BYTE 122u
#define JDL_PAT_BYTE 123u
#define JDL_CHG_STEPS 1u               /* jdl_take_changes: the edit counter, the pattern index or the loop counter moved: read STEPS */
#define JDL_CHG_MIX 2u                 /* the mute / solo counter moved, or (protocol 12) the mixer counter: read MIXER */
#define JDL_STEPS_LOOP_BYTES 107u      /* STEPS with the loop in steps */
/* a page line's length byte (dn2-wishes, confirmed 2026-11-26): bits 0..4 the length, bit 5 always 0; bit 6 the line is centred; bit 7 split at the FIRST double space,
 * the left part at the left, the rest right-aligned at the right edge, the two spaces not drawn. Bits 6 and 7 together, or bit 5, are refused (status 2): never sent.
 * A build that refuses the bits (lp9) answers a page that has them with status 2: it is sent again without, and pages stay plain on that connection */
#define JDL_LINE_LEN 0x1Fu
#define JDL_LINE_CENTRED 0x40u
#define JDL_LINE_SPLIT 0x80u
#define JDL_PAGE_CLOSE 0x01u
#define JDL_PAGE_TITLE 0x02u
#define JDL_PAGE_LINES 7u
#define JDL_PAGE_COLS 31u
#define JDL_PAGE_ARGS_MAX (4u + JDL_PAGE_LINES * (1u + JDL_PAGE_COLS))   /* 228 */
#define JDL_KEYS_MAX 8u
enum jdl_key_kind { JDL_KEY_PRESS = 1, JDL_KEY_RELEASE = 2, JDL_KEY_TURN = 3 };
/* the key codes (dn2-wishes stage 9); encoder pushes 41..48, turns (kind 3) carry the encoder's code */
enum jdl_key_code { JDL_KC_YES = 10, JDL_KC_UP = 11, JDL_KC_NO = 12, JDL_KC_LEFT = 13, JDL_KC_DOWN = 14, JDL_KC_RIGHT = 15, JDL_KC_FUNC = 17 };
struct jdl_key {
    uint8_t kind, code;
    int8_t delta;
};
struct jdl_keys {
    uint8_t n;
    struct jdl_key k[JDL_KEYS_MAX];
};
enum jdl_open_reason { JDL_OPEN_MENU = 0, JDL_OPEN_KEY = 1, JDL_OPEN_HOST_CLOSE = 2, JDL_OPEN_LEASE = 3, JDL_OPEN_DIALOG = 4 };
struct jdl_open {
    uint8_t open, reason;
    uint16_t drawn;                    /* pages the Digitone drew */
};
enum jdl_link_op { JDL_LINK_OFF = 0, JDL_LINK_ON = 1, JDL_LINK_PENDING = 2, JDL_LINK_CANCEL = 3, JDL_LINK_ACK = 4, JDL_LINK_READ = 255 };
enum jdl_link_req_op { JDL_LR_STOP = 0, JDL_LR_START = 1, JDL_LR_PAUSE = 2 };
#define JDL_LR_RECORD 0x01u            /* RECORD was held: RECORD (58) op 1 first */
#define JDL_LR_SECOND_STOP 0x02u       /* a second STOP within 400 ms */
#define JDL_LR_WAS_PAUSED 0x04u
struct jdl_link_req {
    uint8_t op, flags, state, id;
};
/* LIVE STATUS protocol 8 (116 bytes): protocol 7's 89 unchanged (byte 0 says 8), then from byte 89: u8 jank open, u8 reason, u8 sel shown (255 none), u16 pages drawn,
 * u32 pages received (62), u32 key events pushed, u32 key events lost, u8 link on, u8 start pending, u8 last request op (255 none), u8 its flags, u8 its id, u8 acked,
 * u32 requests made */
#define JDL_P8_BYTE 89u
#define JDL_P8_BYTES 116u
struct jdl_live8 {
    uint8_t open, reason, sel;
    uint16_t drawn;
    uint32_t pages, keys, keys_lost;
    uint8_t link_on, pending, req_op, req_flags, req_id, acked;
    uint32_t requests;
};

/* The request-rate record (jdl_stat_*): every request counted where it is made (send() in jank_dn2live.c), by class; every answer by status; a request with no answer
 * within JDL_STAT_TIMEOUT_MS; and requests per second (the last full second, the peak, the last 10 seconds). Read by the diag (hostdiag_rate). */
#define JDL_STAT_CLASSES 8u            /* LIVE 44, STEPS 46, MIXER 45, SCALE 50, PATTERNS 51, PATTERN 60, writes (48 55 56 57 58 61 67 68 69), other */
#define JDL_STAT_PENDING 16u           /* requests waiting for their answer, to tell a timeout */
#define JDL_STAT_TIMEOUT_MS 2000u
struct jdl_stat {
    uint32_t cls[JDL_STAT_CLASSES];    /* requests sent, by class */
    uint32_t st[5];                    /* answers with status 0, 2, 4, 5, other */
    uint32_t timeouts;                 /* requests that got no answer within JDL_STAT_TIMEOUT_MS */
    uint16_t win[10];                  /* requests in each of the last 10 full seconds (a ring), */
    uint16_t cur, last, peak;          /* in the second now running, in the last full second, the most in one second since the start */
    uint8_t win_at, started;
    uint32_t sec_ms;                   /* when the running second began */
    uint16_t pend_seq[JDL_STAT_PENDING];
    uint32_t pend_ms[JDL_STAT_PENDING];
    uint16_t pend_used;                /* bit k: slot k waits for an answer */
    uint8_t pend_next;
};
void jdl_stat_sent(struct jdl_stat *s, uint32_t now_ms, uint16_t seq, uint8_t cmd);   /* a request was made (both send() functions call it) */
uint32_t jdl_stat_total(const struct jdl_stat *s);                 /* requests sent in all */
uint16_t jdl_stat_mean10x10(const struct jdl_stat *s);            /* requests a second over the last 10 full seconds, times 10 */

/* A request's seq counts in bits 0..14 only: bit 15 is the host's "pause the engine" mark of a transfer (Multitone docs/protocol-7d03.md), and a
 * Digitone with Wishes shows TRANSFER: ENGINE PAUSED while messages carry it. 1..0x7FFF, then 1 again (0 is never sent). */
#define JDL_SEQ_MASK 0x7FFFu
uint16_t jdl_seq_next(uint16_t seq);
uint16_t jdl_seq_after(uint16_t a, uint16_t b);                  /* how far a is after b, 0..0x7FFF; "after" when 1..0x3FFF */
#define JDL_SEQ_HALF 0x3FFFu

/* What jank knows of the lpcmd commands: UNKNOWN until one of them is answered. A status 0 to any of them is YES. A status 2 to a one while UNKNOWN is a build without them: that command is
 * latched off (chord_ok, notes_ok, mute_ok, grid_ok), and a refused PROBE (the first STEP NOTES read, or the GRID read at connect) latches all of them (NO). With YES a status 2 is that one request
 * refused (a full chord, a mute of a step with no trig): counted, nothing is latched */
enum jdl_lpcmd { JDL_LPCMD_UNKNOWN = 0, JDL_LPCMD_YES = 1, JDL_LPCMD_NO = 2 };
/* What jank knows of the multi-track cue (dn2-wishes 2026-12-22: CUE SET takes several bits; until then "at most one bit", status 2): UNKNOWN until a CUE SET with several bits is answered, or a
 * cue with several tracks is reported. A status 0 to it (or a reported mask with several bits) is YES; a status 2 to it while UNKNOWN is a build without it: NO for the rest of the connection, and
 * CUE SET then carries one bit at most (the Launchpad moves the one cue, jlapp_set_cue_multi) */
enum jdl_cue_multi { JDL_CUE_MULTI_UNKNOWN = 0, JDL_CUE_MULTI_YES = 1, JDL_CUE_MULTI_NO = 2 };

struct jdl {
    struct jdl_stat stat;              /* the request-rate record */
    struct jdl_status st;              /* the Digitone's last LIVE STATUS */
    uint8_t p8_valid;                  /* protocol >= 8: p8 holds the last status's stage-9 part */
    uint8_t p8_fresh;                  /* ... and it was not taken yet (jdl_take_live8) */
    struct jdl_live8 p8;
    uint8_t jank_ok;                   /* JANK PAGE / OPEN not refused (a build without stage 9): 1 until they are */
    uint8_t align_ok;                  /* pages carry the placing bits: 1 until a page with them is refused (status 2), then plain pages on this connection */
    uint8_t page_resend;               /* that refusal came: the page must go again, plain (jdl_take_page_resend) */
    uint8_t page_bits;                 /* a page with placing bits has been sent; page_seq: the last one's sequence number */
    uint16_t page_seq;
    uint8_t link_ok;                   /* LINK MODE not refused: 1 until it is */
    uint8_t jank_probed;               /* JANK OPEN has been read once on this connection (jdl_probe_jank) */
    struct jdl_keys keys;              /* the last key push, until taken (keys_fresh) */
    struct jdl_open open;              /* the last OPEN (push or reply), until taken (open_fresh) */
    struct jdl_link_req lreq;          /* the last LINK REQUEST, until taken (lreq_fresh) */
    uint8_t keys_fresh, open_fresh, lreq_fresh;
    uint8_t live7_fresh;               /* a protocol-7 status came and was not taken (jdl_take_live7) */
    uint8_t transport_ok, transport_fresh, transport_state;   /* TRANSPORT (61) not refused; its last answer, until taken */
    uint8_t transport_probed;          /* TRANSPORT has been read once on this connection (jdl_probe_transport) */
    uint8_t chain_ok, chain_fresh;     /* CHAIN (59) not refused; its last answer, until taken */
    uint32_t chain_busy;               /* CHAIN answered 5 (queue full): that request lost */
    struct jdl_chain ch;
    struct jdl_patterns pb;            /* the last PATTERNS answer, until taken (patterns_fresh) */
    struct jdl_pattern pc;             /* the last PATTERN answer, until taken (pattern_fresh) */
    uint8_t patterns_fresh, pattern_fresh;
    uint8_t patterns_ok;               /* PATTERNS has not been refused (status 2): 1 until it is */
    uint8_t pattern_ok;                /* PATTERN has not been refused by a build without it: 1 until it is */
    struct jdl_scale sc;               /* the last SCALE answer (or SCALE SET's), until taken (scale_fresh) */
    uint8_t scale_fresh;
    uint8_t scale_ok;                  /* SCALE has not been refused (status 2): 1 until it is */
    uint8_t scale_set_ok;              /* SCALE SET has not been refused (an older Digitone build): 1 until it is */
    uint32_t scale_set_refused;        /* SCALE SET answered 2 by a build that has it (protocol >= 5): that write refused, the next may go */
    uint32_t cue_set_refused;          /* CUE SET answered 2 (a bad argument), 4 or 5: that request only */
    uint8_t cue_multi;                 /* does this Digitone cue several tracks at once (CUE SET with several bits)? enum jdl_cue_multi; no protocol number says it */
    uint16_t cue_multi_seq;            /* the sequence number of the last CUE SET sent with several bits: its answer decides cue_multi */
    uint8_t mix_set_ok;                /* MIXER SET / MUTE SET have not been refused by a build without them: 1 until they are */
    uint32_t mix_set_refused;          /* ... answered 2 or 5 by a build that has them: that write refused */
    uint8_t chord_ok;                  /* STEP ops 3 / 4 (add / remove a note of the chord) have not been refused (status 2: a build without them): 1 until they are */
    uint16_t chord_seq;                /* the sequence number of the last op 3 / 4 sent: its refusal is the one that clears chord_ok */
    uint8_t lpcmd;                     /* does this Digitone have the dn2-wishes lpcmd commands (STEP ops 3 / 4, 74 STEP NOTES, 75 STEP MUTE, 73 GRID SPEED)? enum jdl_lpcmd; LIVE STATUS does not say (no protocol number) */
    uint32_t chord_full;               /* op 3 / 4 answered 2 by a Digitone that has them (lpcmd YES): that write refused, a full chord of 8; the app says CHORD FULL */
    uint8_t mute_ok;                   /* STEP MUTE (75) has not been refused by a build without it (status 2 while the lpcmd commands are not known to be there): 1 until it is */
    uint16_t mute_seq;                 /* the sequence number of the last STEP MUTE sent */
    uint32_t mute_refused;             /* STEP MUTE answered 2 by a Digitone that has it (a step with no trig): that write only, nothing latched */
    uint8_t grid_ok;                   /* GRID SPEED (73) has not been refused (a build without it): 1 until it is */
    uint8_t grid_probed;               /* the first GRID read has been sent on this connection (jdl_probe_grid) */
    uint16_t grid_read_seq;            /* the sequence number of the last GRID read: only its answer is taken (a SET's answer shows the old value) */
    uint8_t grid_has_read, grid_fresh;
    struct jdl_grid gr;                /* the last answer to a GRID read, until taken (grid_fresh) */
    uint32_t grid_busy, grid_refused;  /* GRID SET answered 5 (queue full) / 2 by a Digitone that has the lpcmd commands */
    uint8_t notes_ok;                  /* STEP NOTES (74) has not been refused (status 2: a build without it): 1 until it is */
    struct jdl_step_notes sn;          /* the last STEP NOTES answer, until taken (sn_fresh) */
    uint8_t sn_fresh;
    uint8_t loop_ok, length_ok;        /* LOOP (68) / LENGTH (69) have not been refused by a build without them (status 2): 1 until they are */
    uint8_t loop_fresh, loop_start, loop_len;   /* LOOP's last answer (the echo), until taken */
    uint8_t length_fresh, length_track, length_steps;   /* LENGTH's last answer, until taken */
    uint32_t loop_busy, length_busy;   /* answered 5 (queue full) */
    uint8_t pages_ok;                  /* PAGES (67) has not been refused by a build without it (status 2): 1 until it is */
    uint8_t pages_fresh, pages_mask;   /* its last answer's mask, until taken */
    uint32_t pages_busy;               /* PAGES answered 5 (queue full) */
    uint8_t record_ok;                 /* RECORD has not been refused by a build without it (status 2): 1 until it is */
    uint32_t record_busy;              /* RECORD answered 6: GRID or STEP RECORDING is on, the Digitone did not arm */
    struct jdl_mixer mx;               /* the last MIXER answer, until taken (mixer_fresh) */
    uint8_t mixer_fresh;
    struct jdl_page pg;                /* the last STEPS answer, until taken (page_fresh) */
    uint8_t page_fresh;
    uint32_t step_busy, step_refused;  /* STEP / STEPS answered 5 (queue full) / 2 (refused) */
    uint16_t seq;
    uint8_t state;                     /* enum jdl_state */
    uint8_t no_push;                   /* LIVE ON without the note push (jdl_want_push) */
    uint8_t dac;                       /* the DAC bit with the note push too (jdl_want_dac) */
    uint8_t dacvol, dacvol_refused;    /* "my DAC follows VOL" wanted (jdl_want_dacvol); the Digitone refused it (status 2): not sent again until jdl_init */
    uint8_t on_vol, on_vol_ok;         /* the last LIVE ON carried it (its seq: on_seq); the Digitone answered that LIVE ON with 0 */
    uint16_t on_seq;
    uint8_t dn2_proto;                 /* the protocol the Digitone last said in a LIVE STATUS: kept across jdl_restart, forgotten by jdl_init (0: not known) */
    uint8_t play_ok;                   /* PLAY has not been refused (status 2): 1 until it is */
    uint8_t msg_ok;                    /* MESSAGE has not been refused (status 2: a Digitone build without it): 1 until it is */
    uint8_t dbg_ok;                    /* DEBUG LOG has not been refused (status 2: a build without it; our lines are always 1..40 bytes) */
    uint8_t asked;                     /* a live request has been sent, at sent_ms */
    uint32_t on_ms;                    /* the last LIVE ON */
    uint8_t on_sent, relive;           /* a LIVE ON has been sent; "not live" answers since it last stayed live (jdl_poll's back-off) */
    uint32_t sent_ms, status_ms;       /* the last request of any kind (the lease), the last LIVE STATUS asked (the fast status of protocol 7) */
    uint16_t read_seq, select_seq;     /* the last active-track read and the last select sent */
    uint8_t has_read, has_select;
    uint8_t read_ok;                   /* the no-argument TRACK read has not been refused (status 2): 1 until it is */
    uint8_t play_probed;               /* PLAY has been asked about on this connection (jdl_probe_play) */
    uint8_t p11_base, p11_chg;         /* protocol 11: the counters of the last status are the baseline; the changes since jdl_take_changes (JDL_CHG_*) */
    uint8_t p11_edit, p11_mix, p11_loop, p11_pat;
    uint8_t p12_base, p12_fad;         /* protocol 12: the mixer counter of the last status, once there is a baseline */
    uint8_t fresh, active;             /* an answer to the last read, not yet taken: the Digitone's active track */
};

enum jdl_in {
    JDL_IN_IGNORED,                    /* not a frame of the channel */
    JDL_IN_REPLY,                      /* a reply: the state may have changed */
    JDL_IN_PUSH,                       /* a note push: *count notes in the array given */
    JDL_IN_JANK                        /* stage 9: keys, OPEN (pushed, or the read's answer) or a LINK REQUEST (jdl_take_keys / jdl_take_open / jdl_take_link_request) */
};

/* Stage 9 (core/jank_dn2live9.c). jdl_jank_page: the page (core/jank_oled_text.h) as a JANK PAGE, with the placing bits while align_ok; 0 unless live and not refused.
 * jdl_probe_jank: one OPEN read when live control comes up (is the page open, and is stage 9 there); once per connection. jdl_link_mode: op an enum jdl_link_op (ms and
 * id for PENDING, id for ACK); 0 unless live and not refused. The takes: the last push (or OPEN reply), once (1 and *out filled), else 0. jdl_take_page_resend: 1 once
 * after a page with placing bits was refused (send the page again: it goes plain now) */
struct jot_page;
size_t jdl_jank_page(struct jdl *d, uint32_t now_ms, const struct jot_page *p, uint8_t *out, size_t cap);
size_t jdl_probe_jank(struct jdl *d, uint32_t now_ms, uint8_t *out, size_t cap);
size_t jdl_link_mode(struct jdl *d, uint32_t now_ms, uint8_t op, uint16_t ms, uint8_t id, uint8_t *out, size_t cap);
int jdl_take_keys(struct jdl *d, struct jdl_keys *out);
int jdl_take_open(struct jdl *d, struct jdl_open *out);
int jdl_take_link_request(struct jdl *d, struct jdl_link_req *out);
int jdl_take_page_resend(struct jdl *d);
int jdl_take_live8(struct jdl *d, struct jdl_live8 *out);     /* the protocol-8 part of the last LIVE STATUS, once per status */
/* (jank_dn2live.c's jdl_input calls these) a stage-9 frame: 1 when taken (*kind what jdl_input returns), 0 when it is not one; the protocol-8 part of a LIVE STATUS.
 * JDL_STAGE9 0 (a unit without Jank's page and LINK MODE: the FM-1 hosting a Digitone, 2026-12-04): stubs, and jank_dn2live9.c is not built */
struct jd2_reply;
#if JDL_STAGE9
int jdl9_input(struct jdl *d, const struct jd2_reply *r, enum jdl_in *kind);
void jdl9_status(struct jdl *d, const uint8_t *s, size_t n);
#else
static inline int jdl9_input(struct jdl *d, const struct jd2_reply *r, enum jdl_in *kind)
{
    (void)d;
    (void)r;
    (void)kind;
    return 0;
}
static inline void jdl9_status(struct jdl *d, const uint8_t *s, size_t n)
{
    (void)d;
    (void)s;
    (void)n;
}
#endif
#define JDL_JANK_PAGE_SX_MAX (6u + (3u + JDL_PAGE_ARGS_MAX) + (3u + JDL_PAGE_ARGS_MAX + 6u) / 7u + 1u)   /* 271: the longest page's SysEx */

void jdl_init(struct jdl *d);
/* live control afresh as jdl_init does, but what the Digitone said about itself (its protocol) is kept: a Launchpad that comes (or a Digitone that stays) does not
 * make the next LIVE ON forget it. jdl_init (the Digitone went) forgets it. Only on a struct that was jdl_init'ed already. */
void jdl_restart(struct jdl *d);
/* the next LIVE ON is sent at once (the role changed: a Launchpad left or came; jdl_want_push says which): what the Digitone said is kept */
void jdl_reask(struct jdl *d);
/* LIVE ON asks for the note push (the Launchpad's lights) only while on (jdl_init: on); the Digitone alone (Jank's menu, LINK MODE) needs none: from protocol 15
 * it says "jank is the audio DAC" instead (bit 1, only after a LIVE STATUS showed protocol >= 15; an older Digitone takes 0). Taken at the next LIVE ON */
void jdl_want_push(struct jdl *d, int on);
/* a host that is the Digitone's audio DAC WITH a Launchpad too (the FM-1: the Digitone's cue audio comes over its USB, the User 2026-12-04): LIVE ON says both, the note
 * push and the DAC role (what 3), once the Digitone said protocol >= 15. Off (jdl_init, and Jank: its DAC role is only without a Launchpad): as jdl_want_push says. Taken at the
 * next LIVE ON; jdl_init / jdl_restart turn it off */
void jdl_want_dac(struct jdl *d, int on);
/* protocol 17 (dn2-wishes 1.1.0, LC_DACVOL): with the DAC role, LIVE ON also says "my DAC follows VOL" (bit 3, 0x08) while on: the Digitone then sends the cue without its
 * VOL, and the host's DAC takes VOL from LIVE STATUS byte 129 (jdl_dacvol_on, jdl_cue_vol). Only once a LIVE STATUS showed protocol >= 17; a Digitone that refuses the bit
 * (status 2) gets LIVE ON again at once without it, and never again until jdl_init. Taken at the next LIVE ON; jdl_init / jdl_restart turn it off */
void jdl_want_dacvol(struct jdl *d, int on);
/* 1: live, and the LIVE ON the Digitone took said "my DAC follows VOL": the DAC's level is jdl_cue_vol; 0: the Digitone applies VOL itself, the DAC stays at its fixed level */
int jdl_dacvol_on(const struct jdl *d);
/* VOL (LIVE STATUS byte 129, 0..127) as the last status or CUE SET answer said it; 127 before one did */
uint8_t jdl_cue_vol(const struct jdl *d);
int jdl_is_live(const struct jdl *d);
int jdl_can_play(const struct jdl *d);                       /* live, and PLAY has not been refused */

/* the request to send now, F0 .. F7 into out, its length; 0 when there is nothing to send yet. LIVE ON while not live (every JDL_ASK_MS, every JDL_IDLE_ASK_MS
 * after a 7 or a 2), a LIVE STATUS every JDL_KEEPALIVE_MS while live (every JDL_STATUS_FAST_MS once the Digitone said protocol 7) */
size_t jdl_poll(struct jdl *d, uint32_t now_ms, uint8_t *out, size_t cap);
/* a request, only while live (else 0): the active track, a PLAY. A request also keeps the lease */
size_t jdl_track(struct jdl *d, uint32_t now_ms, uint8_t track, uint8_t *out, size_t cap);
size_t jdl_play(struct jdl *d, uint32_t now_ms, uint8_t track, enum jdl_play_op op, uint8_t note, uint8_t vel, uint8_t *out, size_t cap);
/* The scale (only while live, else 0). jdl_scale_read: the cheap poll; jdl_scale_set: scale 0..35, root 0..11 or JDL_ROOT_UNCHANGED, and only while SCALE SET has not been
 * refused. jdl_take_scale: the last answer (a read's or a set's), once (1 and *out filled), else 0 */
size_t jdl_scale_read(struct jdl *d, uint32_t now_ms, uint8_t *out, size_t cap);
size_t jdl_scale_set(struct jdl *d, uint32_t now_ms, uint8_t scale, uint8_t root, uint8_t *out, size_t cap);
int jdl_take_scale(struct jdl *d, struct jdl_scale *out);

/* The mixer read (only while live, else 0). jdl_take_mixer: the last MIXER answer, once (1 and *out filled), else 0 */
size_t jdl_mixer_read(struct jdl *d, uint32_t now_ms, uint8_t *out, size_t cap);
int jdl_take_mixer(struct jdl *d, struct jdl_mixer *out);
/* The mixer writes (Digitone stage 6; each applies at its next UI pass, 16 waiting answers status 5; a build without them answers status 2 once and they stop).
 * MIXER SET {track 0..15 (255 = the active one), param (enum jdl_mix_param), value 0..127}; MUTE SET {which 0 mute / 1 solo, u16 mask (bit t = track t + 1)}: the whole mask. Jank sends which 0 (mute) only:
 * SOLO is dropped from the Digitone's live control (the User 2026-12-22; the Digitone refuses which 1 with status 2 from then on, and LIVE STATUS / MIXER still report the solo mask, read only):
 * jdl_mute_set with which 1 sends nothing (0). A refused MUTE SET is counted once (mix_set_refused) and never sent again by itself */
size_t jdl_mixer_set(struct jdl *d, uint32_t now_ms, uint8_t track, enum jdl_mix_param param, uint8_t value, uint8_t *out, size_t cap);
size_t jdl_mute_set(struct jdl *d, uint32_t now_ms, uint8_t which, uint16_t mask, uint8_t *out, size_t cap);
/* CUE SET (76, protocol 14 only; 0 and nothing sent on an older Digitone, when not live, a mode over 2, or more than one bit once the Digitone has refused several: cue_multi NO): request
 * `u8 mode (0 off, 1 dim, 2 bright), u16 mask` (big-endian, bit t = track t + 1, 0 = off; several bits: several tracks cued, dn2-wishes' multi-track cue of 2026-12-22, which LIVE STATUS does not
 * announce: jdl.cue_multi learns it from the answers), reply the state (its answer `u8 cue mode, u8 mode, u16 mask, u8 A, u8 B` is the state after: it comes back through jdl_take_live7 with cue_ack set). One request per call, no retry: status 2 or 5
 * ends that request (counted in cue_set_refused), 4 (not live) is live control's usual: LIVE ON again. The state also comes with every LIVE STATUS (bytes 125..130) */
size_t jdl_cue_set(struct jdl *d, uint32_t now_ms, uint8_t mode, uint16_t mask, uint8_t *out, size_t cap);
/* 1 while the last LIVE STATUS has the track cue (protocol 14) */
int jdl_proto14(const struct jdl *d);
/* 0 once the Digitone has refused a CUE SET with several bits (a build before the multi-track cue): the Launchpad then cues one track at a time */
int jdl_cue_multi_ok(const struct jdl *d);
/* RECORD (58): on 0 / 1 (255 reads). 0 unless live control is on and the Digitone has not said it lacks RECORD */
size_t jdl_record(struct jdl *d, uint32_t now_ms, uint8_t on, uint8_t *out, size_t cap);
/* PAGES (67): loop the pages whose bit is set (0: all pages, no loop). 0 bytes for a mask past JDL_PAGES_MASK_MAX or once the build has refused it. jdl_take_pages: the last answer's
 * mask, once (1 and *mask filled), else 0 */
size_t jdl_pages(struct jdl *d, uint32_t now_ms, uint8_t mask, uint8_t *out, size_t cap);
int jdl_take_pages(struct jdl *d, uint8_t *mask);
/* LOOP (68): loop `len` steps from step `start` (len 0: clear). LENGTH (69): the pattern's (JDL_LENGTH_ALL) or a track's length in steps. 0 bytes for arguments the Digitone would refuse, unless live, or once
 * the build has refused it. jdl_take_loop / jdl_take_length: the last answer's echo, once (1 and the values filled), else 0 */
size_t jdl_loop(struct jdl *d, uint32_t now_ms, uint8_t start, uint8_t len, uint8_t *out, size_t cap);
size_t jdl_length(struct jdl *d, uint32_t now_ms, uint8_t track, uint8_t steps, uint8_t *out, size_t cap);
int jdl_take_loop(struct jdl *d, uint8_t *start, uint8_t *len);
int jdl_take_length(struct jdl *d, uint8_t *track, uint8_t *steps);
/* PATTERNS (51): bank 0..7 or JDL_BANK_PLAYING; 0 unless live and not refused. PATTERN (60, provisional): pattern 0..127, how an enum jdl_pattern_how (a read sends pattern 0);
 * 0 unless live and not refused. jdl_take_patterns / jdl_take_pattern: the last answer, once (1 and *out filled), else 0 */
size_t jdl_patterns_read(struct jdl *d, uint32_t now_ms, uint8_t bank, uint8_t *out, size_t cap);
size_t jdl_pattern(struct jdl *d, uint32_t now_ms, uint8_t pattern, uint8_t how, uint8_t *out, size_t cap);
int jdl_take_patterns(struct jdl *d, struct jdl_patterns *out);
int jdl_take_pattern(struct jdl *d, struct jdl_pattern *out);
/* TRANSPORT (61): op an enum jdl_transport_op; 0 unless live and not refused. jdl_probe_transport: one read right after live control comes up (its refusal, or the state, is
 * known before the first press); once per connection. jdl_take_transport: the last answer's state, once, else -1 */
size_t jdl_transport(struct jdl *d, uint32_t now_ms, uint8_t op, uint8_t *out, size_t cap);
size_t jdl_probe_transport(struct jdl *d, uint32_t now_ms, uint8_t *out, size_t cap);
int jdl_take_transport(struct jdl *d);
/* CHAIN (59): SET n (JDL_CHAIN_MIN..JDL_CHAIN_MAX) patterns 0..127, CLEAR, READ from `first`; 0 unless live, not refused and valid. jdl_take_chain: the last answer (its READ
 * part), once */
size_t jdl_chain_set(struct jdl *d, uint32_t now_ms, const uint8_t *patterns, size_t n, uint8_t *out, size_t cap);
size_t jdl_chain_clear(struct jdl *d, uint32_t now_ms, uint8_t *out, size_t cap);
size_t jdl_chain_read(struct jdl *d, uint32_t now_ms, uint8_t first, uint8_t *out, size_t cap);
int jdl_take_chain(struct jdl *d, struct jdl_chain *out);
/* the protocol-7 part of the last LIVE STATUS, once per status (1 and *out filled), else 0 */
int jdl_take_live7(struct jdl *d, struct jdl_live7 *out);
/* LIVE ERASE: bit t of `tracks` = erase on for track t, 0 = all off (the Delete button held / let go). The answer is LIVE STATUS. 0 unless live control is on */
size_t jdl_erase(struct jdl *d, uint32_t now_ms, uint16_t tracks, uint8_t *out, size_t cap);

/* Step pages and edits (only while live; 0 for invalid arguments, which the Digitone would refuse). jdl_take_page: the last STEPS answer, once (1 and *out filled), else 0 */
size_t jdl_steps_read(struct jdl *d, uint32_t now_ms, uint8_t track, uint8_t page, uint8_t *out, size_t cap);
size_t jdl_step_edit(struct jdl *d, uint32_t now_ms, uint8_t track, uint8_t step, enum jdl_step_op op, uint8_t note, uint8_t vel, uint8_t len, uint8_t *out, size_t cap);
int jdl_take_page(struct jdl *d, struct jdl_page *out);
/* GRID SPEED (73): request `u8 track (0..15)` reads, `u8 track, u8 grid` (0 1/4, 1 1/8, 2 1/16, 3 1/32: enum jlapp_grid) sets; both answer `u8 track, u8 grid (the division now, 255 = another speed), u8 speed index (0..6),
 * u8 mode (1 per-track speeds, 0 one speed for the pattern)`. After a SET the answer still shows the OLD value (the write is queued for the UI pass): jank reads again a little later and takes only the answers
 * to its READS. In per-pattern mode (the stock default) one speed holds for the whole pattern, so a set changes every track. Status 2: a bad argument (or a build without it: grid_ok 0 and, while the lpcmd
 * commands are not known to be there, the others with it); 4 / 7 not live (a set only); 5 queue full */
size_t jdl_grid_read(struct jdl *d, uint32_t now_ms, uint8_t track, uint8_t *out, size_t cap);
size_t jdl_grid_set(struct jdl *d, uint32_t now_ms, uint8_t track, uint8_t grid, uint8_t *out, size_t cap);
/* the first GRID read of a connection (the track's): it tells at once whether this Digitone has the lpcmd commands (a refusal latches them all off), and gives the speed before the first press; once per connection, 0 when not live or asked */
size_t jdl_probe_grid(struct jdl *d, uint32_t now_ms, uint8_t track, uint8_t *out, size_t cap);
int jdl_take_grid(struct jdl *d, struct jdl_grid *out);   /* the answer to the last READ, once (1 and *out filled), else 0 */

/* STEP MUTE (75): `mute` 1 mutes the step's trig (it keeps its notes and does not play), 0 plays it again; the reply is STEP's (`u8 track, u8 step, u8 mute, u8 writes waiting`), the step's flags in STEPS
 * (bit 2, jdl_step.muted) show the result. Status 2: a bad argument, or a mute of a step with no trig (nothing to mute: that write only); 4 / 7 not live, 5 queue full. A build without it answers 2:
 * mute_ok goes 0 while the Digitone is not known to have the lpcmd commands (jdl.lpcmd). 0 bytes unless live, not refused, and the arguments are valid */
size_t jdl_step_mute(struct jdl *d, uint32_t now_ms, uint8_t track, uint8_t step, uint8_t mute, uint8_t *out, size_t cap);

/* STEP NOTES (74): the notes of a step (only while live and not refused; 0 for arguments the Digitone would refuse). jdl_take_step_notes: the last answer, once (1 and *out filled), else 0 */
size_t jdl_step_notes_read(struct jdl *d, uint32_t now_ms, uint8_t track, uint8_t step, uint8_t *out, size_t cap);
int jdl_take_step_notes(struct jdl *d, struct jdl_step_notes *out);

/* A short message for the Digitone's screen (MESSAGE, 54; Jank has no screen of its own): `text` of 1..JDL_MSG_MAX printable ASCII characters, shown `tenths` x 100 ms (0: the
 * Digitone's default, 1 s). Only while live and while MESSAGE has not been refused; else 0 (also for text the Digitone would refuse: empty, too long, a character outside
 * 0x20..0x7e). It changes nothing on the Digitone and never covers one of stock's dialogs. A newer message replaces the one showing. */
int jdl_can_message(const struct jdl *d);
/* A line for the Digitone's debug log (DEBUG LOG, 100; a build without it answers status 2 to the first and none is sent again): `n` of 1..JDL_DEBUG_MAX bytes, a format byte first. 0 when not live, refused
 * before, out of range, or no room in `out` (JDL_DEBUG_SX_MAX). */
size_t jdl_debug_log(struct jdl *d, uint32_t now_ms, const uint8_t *line, size_t n, uint8_t *out, size_t cap);
int jdl_can_debug_log(const struct jdl *d);
size_t jdl_message(struct jdl *d, uint32_t now_ms, const char *text, uint8_t tenths, uint8_t *out, size_t cap);

/* Right after live control comes up: one PLAY "all notes off, every track", which every Digitone with PLAY takes without a sound and one without it refuses (status 2),
 * so the pads know PLAY's answer before the first press (else the first press went out, was refused, and only the later ones were blocked). Once per connection;
 * 0 when not live or already asked */
size_t jdl_probe_play(struct jdl *d, uint32_t now_ms, uint8_t *out, size_t cap);
/* TRACK with no argument asks for the active track (PROPOSED to the Digitone session 2026-11-24, not confirmed; a refusal, status 2, ends the asking). Only the
 * answer to the last read counts, and only when the read was sent after the last select: jdl_take_active gives that track (0..15) once, else -1 */
int jdl_can_read_track(const struct jdl *d);
/* 1 while the Digitone's last LIVE STATUS is protocol 11 with the change signals (the polls then fall back to a safety-net rate); 0 for an older Digitone or none */
int jdl_proto11(const struct jdl *d);
/* the slow safety-net period of a poll: `old_ms` (its rate without the change signals) on an older Digitone, `p11_ms` on protocol 11 (the STEPS poll JDL_STEPS_FALLBACK_MS, the MIXER poll JDL_MIXER_FALLBACK_MS) */
#define JDL_STEPS_FALLBACK_MS 5000u
#define JDL_MIXER_FALLBACK_MS 2000u
uint32_t jdl_fallback_ms(const struct jdl *d, uint32_t old_ms, uint32_t p11_ms);
/* protocol 12 (the mixer counter, JDL_CHG_MIX): 1 while the last LIVE STATUS has it */
int jdl_proto12(const struct jdl *d);
#define JDL_MIXER_FALLBACK12_MS 5000u
/* the MIXER poll's safety-net period: `old_ms` without the change signals, JDL_MIXER_FALLBACK_MS on protocol 11, JDL_MIXER_FALLBACK12_MS on protocol 12 */
uint32_t jdl_mixer_fallback_ms(const struct jdl *d, uint32_t old_ms);
/* the changes (JDL_CHG_*) the statuses showed since the last call, then cleared; the first status of a connection is only the baseline. Always 0 without protocol 11 */
unsigned jdl_take_changes(struct jdl *d);
size_t jdl_track_read(struct jdl *d, uint32_t now_ms, uint8_t *out, size_t cap);
int jdl_take_active(struct jdl *d);

/* a SysEx from the Digitone (F0 .. F7, n bytes). A reply moves the state (0 ok on a live request: live; 7: REMOTE CONTROL off; 2: no live control, or no PLAY; 4: the
 * lease ran out, ask again); a push fills notes (room for JDL_NOTES_MAX) and *count */
enum jdl_in jdl_input(struct jdl *d, const uint8_t *sx, size_t n, struct jdl_note *notes, size_t *count);
#endif
