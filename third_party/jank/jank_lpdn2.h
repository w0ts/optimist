/* SPDX-License-Identifier: GPL-3.0-only */
/* The Launchpad's Digitone II side, platform-free (the User 2026-12-04: the adapter goes into jank's core, so the FM-1 drives a Digitone with the same code as Jank):
 * what a pad press asks of the Digitone, as live-control requests (always SysEx, never a MIDI channel: jank_dn2live.h); live control asked for and kept up; the
 * Digitone's answers and its note push into the jlapp; the reads the Launchpad's pages need (the step pages, the track's division, the mixer, the Session page, the
 * scale, FOLLOW); the transport rule (TRANSPORT probed, the TRANSPORT STOP after the host's MIDI Stop while Link leads). Was firmware/main/usb_lp.c's Digitone half;
 * usb_lp.c is now the ESP-IDF wrapper around it.
 *
 * The platform gives struct jlpd2_io: USB-MIDI packets out (4 bytes each, cable 0) and the room in that queue, its session's transport, Link peers and beat, and,
 * when it has them, its own screen for messages and Jank's menu hooks (stage 9). Times are the platform's ms clock, passed in. One task only: nothing here locks.
 * Host-tested with a fake Digitone (tests/test_lpdn2.c). */
#ifndef JANK_LPDN2_H
#define JANK_LPDN2_H
#include <stddef.h>
#include <stdint.h>
#include "jank_dn2live.h"
#include "jank_dn2rpc.h"
#include "jank_lpapp.h"
#include "jank_lpout.h"

#ifndef JLPD2_DIAG
#define JLPD2_DIAG 1                   /* Jank's diag counters (jank_hostdiag.h, usb stats); the FM-1 builds without: 0 */
#endif
#if JLPD2_DIAG
#include "jank_hostdiag.h"
#endif

#define JLPD2_CABLE 0u                 /* the Digitone's one USB-MIDI cable */
#define JLPD2_RESERVE 4u               /* packets left free in a queue that also carries the clock: the clock must not wait */
#define JLPD2_BATCH 16u                /* packets per send: what fits one bulk packet */
#define JLPD2_REQUEST_MAX 40u          /* a live-control request (the longest, a MESSAGE of 20 characters: 6 + 28 + 1 bytes) */
#define JLPD2_CHAIN_REQUEST_MAX 96u    /* ... a CHAIN SET of 64 patterns: 6 + 79 + 1 bytes (its own buffer) */

/* what the host's session is asked to do (Jank: enum usb_lp_req, app.h, the same values) */
enum jlpd2_session { JLPD2_SESSION_NONE, JLPD2_SESSION_TOGGLE, JLPD2_SESSION_START, JLPD2_SESSION_STOP };

struct jlpd2_io {
    void *ctx;                         /* given back to every call */
    size_t (*room)(void *ctx);         /* packets the Digitone's USB queue takes now */
    void (*send)(void *ctx, const uint8_t *packets, size_t bytes);   /* USB-MIDI packets (4 bytes each) to the Digitone */
    void (*session)(void *ctx, enum jlpd2_session req);   /* the host's session: the Launchpad's start / stop, or follow the Digitone's own keys while Link leads */
    int (*peers)(void *ctx);           /* Link (or Jank radio) peers are there: Link leads the transport */
    int (*playing)(void *ctx);         /* the host's session is playing (the start / stop scene's light, the lower quadrant's rule) */
    int (*clock_playing)(void *ctx);   /* the host's MIDI clock is playing (its MIDI Stop starts the TRANSPORT STOP that follows) */
    int (*beat16)(void *ctx, uint32_t now_ms, uint32_t *tick16);   /* the session's beat in sixteenths, for the step modes' playhead: 0 not known */
    int (*screen)(void *ctx, const char *msg);   /* NULL, or the host's own screen shows the pad logic's message: 1 shown (else it goes to the Digitone's screen) */
    /* Jank's menu on the Digitone's screen and LINK MODE (stage 9, usb_lpmenu.c): each may be NULL */
    void (*menu_init)(void *ctx);
    void (*menu_input)(void *ctx, struct jdl *d, uint32_t now_ms);
    void (*menu_pump)(void *ctx, struct jdl *d, uint32_t now_ms, int live, int live_start);
    void (*menu_sync)(void *ctx, const struct jdl *d);
};

/* the scratch the Digitone's answers are taken into (one at a time: a union; out of the stack, which is small on a USB task) */
union jlpd2_reply {
    struct jdl_page page;
    struct jdl_step_notes snotes;
    struct jdl_mixer mixer;
    struct jdl_chain chain;
    struct jdl_patterns bank;
};

struct jlpd2 {
    struct jlapp *app;                 /* the Launchpad core driving this Digitone */
    struct jlpd2_io io;
#if JLPD2_DIAG
    struct jhd *diag;                  /* Jank's counters */
#endif
    struct jdl jdl;                    /* live control (jank_dn2live.h) */
    struct jd2_sx sx;                  /* the Digitone's SysEx, put together from its packets */
    struct jlo out;                    /* the packets waiting for room */
    uint8_t dn2_up, lpx_up;            /* a Digitone / a Launchpad is there */
    uint8_t dac;                       /* the host is the Digitone's audio DAC with a Launchpad too (jlpd2_set_dac) */
    uint8_t dacvol;                    /* the host's DAC follows VOL (jlpd2_set_dacvol) */
    uint8_t was_live;                  /* live control was on at the last pump: a change to on sends the current track */
    volatile uint8_t dn2_leads;        /* the Digitone leads the transport (no peers, its TRANSPORT answered): read by other tasks */
    uint8_t clock_was_playing, stop_pending;   /* the TRANSPORT STOP that follows the host's MIDI Stop */
    uint32_t stop_ms;
    uint32_t kick_at;                  /* a STEP / LOOP write is read back when this is due */
    uint8_t kick_on;
    uint8_t grid_on, grid_track;       /* a GRID SET is read back (once) when grid_at is due */
    uint32_t grid_at;
    uint32_t read_ms, page_ms, scale_ms, mixer_ms, tr_ms, stale_ms;   /* the last FOLLOW read, step pages read, scale read, mixer read, transport read, stale re-read */
    uint32_t seen_pages_ms;            /* the step modes' last page seen by the pump */
    uint8_t urgent_tries, was_urgent;  /* urgent page reads since a page last came */
    uint8_t chg_mix;                   /* protocol 11: the mute / solo counter moved; read MIXER at the next pass the screen needs it */
    uint8_t mixer_was;                 /* the mixer (or the masks) was wanted at the last pass */
    struct jdl_note notes[JDL_NOTES_MAX];   /* a note push */
    union jlpd2_reply r;
    uint8_t big[JLPD2_CHAIN_REQUEST_MAX];
};

/* a Digitone side for app (jlapp_init'ed: its unit is the Digitone's), no Digitone and no Launchpad yet; diag: Jank's counters (JLPD2_DIAG) */
#if JLPD2_DIAG
void jlpd2_init(struct jlpd2 *p, struct jlapp *app, const struct jlpd2_io *io, struct jhd *diag);
#else
void jlpd2_init(struct jlpd2 *p, struct jlapp *app, const struct jlpd2_io *io);
#endif
/* the host is the Digitone's audio DAC, with a Launchpad too (the FM-1: the Digitone's cue audio comes over its USB): LIVE ON says the DAC role as well as the note push
 * (jdl_want_dac). Off by default; Jank sets it while its headphone DAC plays (usb_lp.c dac_follow_vol). Taken at the next LIVE ON */
void jlpd2_set_dac(struct jlpd2 *p, int on);
/* the host's own DAC follows the Digitone's cue VOL (protocol 17, jdl_want_dacvol): sent with the DAC role. Off by default. Taken at the next LIVE ON */
void jlpd2_set_dacvol(struct jlpd2 *p, int on);
/* the Digitone came / went (it going: the app's Launchpad goes dark, live control and the queue start afresh) */
void jlpd2_dn2_attach(struct jlpd2 *p);
void jlpd2_dn2_detach(struct jlpd2 *p);
/* the Launchpad came / went (live control is asked afresh with / without the note push; it going ends the notes its pads held) */
void jlpd2_lpx_attach(struct jlpd2 *p);
void jlpd2_lpx_detach(struct jlpd2 *p, uint32_t now_ms);
/* one USB-MIDI packet from the Digitone: what jdl_input made of a SysEx it ended (JDL_IN_PUSH: the platform may time it), else -1. A real-time byte moves the
 * step modes' playhead (jlapp_on_dn2_rt) */
int jlpd2_rx(struct jlpd2 *p, const uint8_t pkt[4], uint32_t now_ms);
/* what an act of the app asks of the Digitone */
void jlpd2_act(struct jlpd2 *p, const struct jlapp_act *act, uint32_t now_ms);
/* each pass: live control, the reads, the queue out */
void jlpd2_pump(struct jlpd2 *p, uint32_t now_ms);
/* the app's message: on the host's screen (io.screen) or the Digitone's (MESSAGE) */
void jlpd2_deliver_messages(struct jlpd2 *p, uint32_t now_ms);
/* a whole SysEx into the queue (1), or none of it (0: no room, or no Digitone); jlpd2_send counts the one that found no room as dropped */
int jlpd2_try_sysex(struct jlpd2 *p, const uint8_t *sx, size_t n);
void jlpd2_send(struct jlpd2 *p, const uint8_t *sx, size_t n);
/* the waiting packets out, as far as the queue has room beyond the clock's reserve */
void jlpd2_drain(struct jlpd2 *p);
#endif
