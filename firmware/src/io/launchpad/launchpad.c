/* SPDX-License-Identifier: GPL-3.0-only */
/* A Launchpad X on the USB host plays and edits the FM-1 (FELUCCA_LAUNCHPAD; the X only: jank_fm1.h): jank's Launchpad core
 * (third_party/jank, copied from github.com/w0ts/jank by tools/sync_jank.sh: its core as docs/launchpad.md "Using the core on another
 * unit" says; there it drives a Digitone II through its live control) with the FM-1 as its unit (lp_unit.c). This file is jank's
 * firmware/main/usb_lp.c for the FM-1: the Launchpad's side as there (Programmer mode, its answer, the setup, a settle, the lights
 * as diffs, every light again every LP_REFRESH_MS), the unit's side as calls.
 *
 * The platform (fm1-base's app: ui/opt_launchpad.h) calls, main loop only:
 *   lp_name_ok(name)   1 when the USB device's product name is a Launchpad jank knows
 *   lp_attach(name), lp_detach()   it came / it went (its notes end, the lights' state is forgotten)
 *   lp_in(pkt)         a USB-MIDI packet from it (raw: every cable, SysEx too)
 *   lp_step(now)       the app's clock, the unit's news, what goes out
 *   lp_out(&pkt)       1 and the next packet for it, 0 when none */
#if FELUCCA_LAUNCHPAD
#include "../../../../third_party/jank/jank_fm1.h"   /* the build's switches for jank's core (the FM-1's tracks, the clips) */
#include "../../../../third_party/jank/jank_lpx.c"
#include "../../../../third_party/jank/jank_lpnote.c"
#include "../../../../third_party/jank/jank_lpscales.c"   /* (Optimist's own: SCL's 16) */
#include "../../../../third_party/jank/jank_lpmix.c"
#include "../../../../third_party/jank/jank_lpstep.c"
#include "../../../../third_party/jank/jank_lpclips.c"
#include "../../../../third_party/jank/jank_lpapp.c"
#if JLAPP_UNIT_RT                                /* (LAUNCHPAD_DN2: the core's run-time unit also builds the Digitone's Session page and transport) */
#include "../../../../third_party/jank/jank_lpsess.c"
#include "../../../../third_party/jank/jank_lpsessapp.c"
#include "../../../../third_party/jank/jank_lptrans.c"
#endif
#if FELUCCA_LAUNCHPAD_DN2                        /* the Launchpad drives the FM-1 or a Digitone II: Session + scene 1 / scene 2 (the User 2026-12-04) */
#include "../../../../third_party/jank/jank_lpscales_dn2.c"
#include "../../../../third_party/jank/jank_lpswitch.c"
#include "../../../../third_party/jank/jank_lpout.c"
#include "../../../../third_party/jank/jank_dn2rpc.c"
#include "../../../../third_party/jank/jank_dn2live.c"
#include "../../../../third_party/jank/jank_dn2live9.c"   /* (LINK MODE and its requests: jank_fm1.h JDL_STAGE9) */
#include "../../../../third_party/jank/jank_dn2menu.c"    /* (LINK MODE's rules, jdm_*: what a request is answered and does) */
#include "../../../../third_party/jank/jank_lpdn2.c"   /* (the Digitone side: its live control, the reads, the acts) */
static int lp_dn2_room(void);                    /* the platform's (ui/opt_launchpad.h; the tests' own): packets the Digitone's ring takes now */
static void lp_dn2_tx(uint32_t pkt);             /* one USB-MIDI packet to it */
static int lp_link_beat(int64_t *ub, int32_t *mpb);   /* the platform's: Link's session beat now (micro-beats) and tempo (us a beat); 0 not running */
#endif
#endif
#include "lp_unit.c"
#if FELUCCA_LAUNCHPAD
#define LP_ATTACH_MS 500u                        /* (jank's usb_lp.c: ATTACH_WAIT_MS, ACK_WAIT_MS, ACK_TRIES, SETTLE_MS, REFRESH_MS) */
#define LP_ACK_MS 400u
#define LP_ACK_TRIES 4u
#define LP_SETTLE_MS 400u
#define LP_REFRESH_MS 2000u
#define LP_BATCH 16u                             /* lights a jlx_diff call (the call's buffer holds 24); a pass makes calls until the ring is full (LP_OUT) */
#define LP_OUT 32u                               /* packets waiting for fm1-base's ring (a power of two): a batch of lights, or a SysEx */
#define LP_NEWS_MS 100u                          /* the step pages, the mixer, the scale, the clips, the track: this often */

static struct {
    struct jlapp app;
    struct jlx_frame shown;
    const struct jlx_model *m;
    uint32_t out[LP_OUT];                        /* what goes to the Launchpad, in order (a ring: out_r .. out_w) */
    uint8_t out_r, out_w;
    uint8_t up, init, programmer_pending, setup_pending, tries;
    uint32_t try_at, settle_at, refresh_at, news_ms;
    uint8_t sel_seen, playing_seen, scale_seen, root_seen;
#if FELUCCA_LAUNCHPAD_DN2
    struct jlapp dn2;                            /* the Digitone II as the core's unit 1 (its own state, kept across a switch) */
    struct jlsw sw;                              /* the switch between the two (jank_lpswitch.h) */
    uint8_t dn2_up;                              /* the Digitone is on the USB host */
    uint8_t units_init;
    struct jlpd2 d2;                             /* its live control and reads (jank_lpdn2.h) */
#endif
} lp;
#if FELUCCA_LAUNCHPAD_DN2
#define LP_ACTS_MAX JLSW_ACTS_MAX
#else
#define LP_ACTS_MAX JLAPP_ACTS_MAX
#endif

static void lp_send(const uint8_t *b, size_t n)  /* n bytes of packets for the Launchpad (whole or not at all: a cut SysEx is lost) */
{
    size_t i;
    if (LP_OUT - (uint8_t)(lp.out_w - lp.out_r) < n / 4u)
        return;
    for (i = 0; i + 4u <= n; i += 4u)
        lp.out[lp.out_w++ % LP_OUT] = (uint32_t)b[i] | (uint32_t)b[i + 1] << 8 | (uint32_t)b[i + 2] << 16 | (uint32_t)b[i + 3] << 24;
}
static uint32_t lp_room(void) { return LP_OUT - (uint8_t)(lp.out_w - lp.out_r); }
static void lp_clips_news(void)                  /* the clips page shows only this: after a launch at once, and with the news */
{
#if FELUCCA_PATTERNS
    struct jlcl_track t[JLCL_TRACKS];
    uint32_t scenes = lu_clips(t);
    jlapp_on_clips(&lp.app, t, scenes);
#endif
}

/* ------------------------------------------------------------------ the core's acts on the FM-1 --- */
static void lp_act(const struct jlapp_act *a)
{
    uint32_t jt = a->track;
    switch (a->kind) {
    case JLAPP_ACT_NOTE_ON:
    case JLAPP_ACT_NOTE_OFF:
    case JLAPP_ACT_TRACK_ON:
    case JLAPP_ACT_TRACK_OFF:
        lu_play(jt, a->note, a->vel, a->kind == JLAPP_ACT_NOTE_ON || a->kind == JLAPP_ACT_TRACK_ON, a->kind >= JLAPP_ACT_TRACK_ON);
        return;
    case JLAPP_ACT_SELECT:
        if (jt < LU_TRACKS && lu_trk(jt) != song.sel)
            track_select(lu_trk(jt));
        return;
    case JLAPP_ACT_STEP:
        lu_step(jt, a->step, a->op, a->note, a->vel, a->op >= JDL_STEP_ADD ? a->len : 0u);
        return;
    case JLAPP_ACT_LOOP:
        lu_loop(jt, a->note, a->vel, a->len, a->op);
        return;
    case JLAPP_ACT_SCALE:                        /* the scale page: the selected part's SCL and ROOT */
        if (!IS_DRUMK(song.sel) && a->note < NSCALES && a->vel < 12u) {
            trk[song.sel].p[P_SCALE] = a->note;
            trk[song.sel].p[P_ROOT] = a->vel;
            ui.redraw = 1;                       /* (every band again in place, no black fill: STEP's roll shades by the scale and its signature does not hold it) */
        }
        return;
    case JLAPP_ACT_MIX:
        lu_mix_set(jt, a->op, a->vel);
        return;
    case JLAPP_ACT_MUTE:
        lu_mute_set(a->op, a->note | (uint32_t)a->step << 8);
        return;
    case JLAPP_ACT_RECORD:                       /* the Record button: vel 1 arm, 0 off */
        lu_rec(a->vel);
        return;
    case JLAPP_ACT_REC_RING:                     /* Record held: the panel's ring starts (vel 1) or goes (vel 0) */
        lu_rec_ring(jt, a->vel);
        return;
    case JLAPP_ACT_REC_CLEAR:                    /* ... and its end: the panel's clear */
        lu_rec_clear();
        return;
    case JLAPP_ACT_ERASE:                        /* the Delete button, held: vel 1 on, 0 off (the sequencer wipes the track's steps as it plays them) */
        lu_erase(jt, a->vel);
        return;
    case JLAPP_ACT_STEP_MUTE:                    /* Mute held + a step pad: the step's mute (op 1 muted, 0 on) */
#if FELUCCA_AUTO
        lu_step_mute(jt, a->step, a->op);
#endif
        return;
    case JLAPP_ACT_GRID:                         /* scene 3: the track's step division (note: 0 1/4, 1 1/8, 2 1/16, 3 1/32) */
        lu_grid_set(jt, a->note);
        return;
    case JLAPP_ACT_UNDO:                         /* scenes 1 and 2: the panel's undo and redo */
    case JLAPP_ACT_REDO:
        lu_undo(a->kind == JLAPP_ACT_REDO);
        return;
    case JLAPP_ACT_TRANSPORT:
    case JLAPP_ACT_DN2_TRANSPORT:                /* (the FM-1 leads its transport: a toggle, or jdl_transport_op's 0 stop 1 play) */
        lu_transport(a->kind == JLAPP_ACT_TRANSPORT ? !song.playing : a->vel == JDL_TR_PLAY);
        return;
#if FELUCCA_PATTERNS
    case JLAPP_ACT_CLIP:
        lu_clip(jt, a->note, a->vel);
        lp_clips_news();
        return;
    case JLAPP_ACT_SCENE:
        lu_scene(a->note);
        lp_clips_news();
        return;
#endif
    default:                                     /* PATTERN, CHAIN: not on the FM-1 (compiled away: jank_fm1.h) */
        return;
    }
}

/* ------------------------------------------------------------------ the unit's news --- */
static void lp_undo_news(void)                   /* UNDO and REDO act only when the panel's history has a level: told every pass and before each press, so a press right after an edit finds it. The same for what Mute, Solo
                                                  * and Grid toggle from: the mute and solo masks (a whole mask is written: stale ones would clobber the panel's own) and the current track's step division */
{
    uint32_t mute, solo;
    jlapp_set_undo(&lp.app, undo_can(0), undo_can(1));
    lu_masks(&mute, &solo);
    jlapp_set_masks(&lp.app, mute, solo);
    jlapp_set_grid(&lp.app, lu_grid_of(lp.app.n.track));
}
static void lp_news(uint32_t now)
{
    struct jdl_note b[8];
    uint8_t want[JLST_WANT_MAX];
    uint32_t k = lu_trk(lp.app.n.track), sel = song.sel, abs;
    size_t i, n;
    while ((n = lu_played(b, sizeof b / sizeof b[0])) != 0)   /* the notes played: the lights, every pass */
        jlapp_on_push(&lp.app, b, n);
    jlapp_set_record(&lp.app, 1, 1, lu_rec_bits(), 0);   /* the Record button's light: the FM-1's own arm and take, every pass (the panel's REC key moves it too) */
    lp_undo_news();
    if (song.playing != lp.playing_seen) {      /* the start / stop button */
        lp.playing_seen = song.playing;
        jlapp_set_transport(&lp.app, song.playing);
    }
    abs = song.playing ? trk[k].seq_abs : SEQ_NONE;   /* the step modes' playhead: the track's 16ths */
#if FELUCCA_PATTERNS
    if (abs != SEQ_NONE)
        abs -= trk[k].org;                       /* (from the pattern's step 1, as the loop counts: seq.c trk_idx) */
#endif
    jlapp_set_beat(&lp.app, abs != SEQ_NONE, abs != SEQ_NONE ? abs : 0u);
    if (now - lp.news_ms < LP_NEWS_MS && !jlapp_step_urgent(&lp.app))
        return;
    lp.news_ms = now;
    for (i = 0, n = jlapp_step_wanted(&lp.app, want); i < n; i++) {   /* a step mode's pages of the current track */
        struct jdl_page pg;
        if (lu_page(lp.app.n.track, want[i], &pg))
            jlapp_on_page(&lp.app, &pg);
    }
    if (jlapp_mixer_wanted(&lp.app)) {
        struct jdl_mixer mx;
        lu_mixer(&mx);
        jlapp_on_mixer(&lp.app, &mx);
    }
    if (!IS_DRUMK(sel) && (trk[sel].p[P_SCALE] != lp.scale_seen || trk[sel].p[P_ROOT] != lp.root_seen)) {
        lp.scale_seen = (uint8_t)trk[sel].p[P_SCALE];   /* (the FM-1's change: the Launchpad follows) */
        lp.root_seen = (uint8_t)trk[sel].p[P_ROOT];
        jlapp_on_dn2_scale(&lp.app, lp.scale_seen, 1, lp.root_seen);
    }
    if (jlapp_following(&lp.app) && sel != lp.sel_seen)
        jlapp_on_active_track(&lp.app, sel);
    lp.sel_seen = (uint8_t)sel;
    lp_clips_news();
}
#ifdef OP_LPMSG_MAX
_Static_assert(JLAPP_MSG_MAX <= OP_LPMSG_MAX, "the UI's Launchpad message buffer (op_state.c) holds jank's longest message");
#endif
static void lp_messages(void)
{
    static char m[JLAPP_MSG_MAX];
    if (jlapp_take_message(&lp.app, m, sizeof m))
        ui_lpmsg(m);                             /* (full screen in the large face, about 1 s: ui/optimist/op_state.c) */
}
#if FELUCCA_LAUNCHPAD_DN2
static void lp_dn2_act(const struct jlapp_act *a)   /* the Digitone's act: to its live channel (jank_lpdn2) */
{
    jlpd2_act(&lp.d2, a, fm1_ms);
}
static size_t lpd_room(void *ctx) { int n = lp_dn2_room(); (void)ctx; return n > 0 ? (size_t)n : 0u; }
static void lpd_send(void *ctx, const uint8_t *b, size_t n)
{
    size_t i;
    (void)ctx;
    for (i = 0; i + 4u <= n; i += 4u)
        lp_dn2_tx((uint32_t)b[i] | (uint32_t)b[i + 1] << 8 | (uint32_t)b[i + 2] << 16 | (uint32_t)b[i + 3] << 24);
}
static void lpd_session(void *ctx, enum jlpd2_session r)   /* the FM-1 leads (the User 2026-12-04): the Digitone's start / stop is the FM-1's */
{
    (void)ctx;
    if (r == JLPD2_SESSION_TOGGLE)
        lu_transport(!song.playing);
    else if (r == JLPD2_SESSION_START || r == JLPD2_SESSION_STOP)
        lu_transport(r == JLPD2_SESSION_START);
}
static int lpd_peers(void *ctx) { (void)ctx; return 1; }   /* (the host leads the transport: the start / stop scene asks the FM-1) */
static int lpd_playing(void *ctx) { (void)ctx; return song.playing != 0; }
static int lpd_beat16(void *ctx, uint32_t now, uint32_t *t) { (void)ctx, (void)now, (void)t; return 0; }
static int lpd_screen(void *ctx, const char *m) { (void)ctx; ui_lpmsg(m); return 1; }   /* (the FM-1's screen only, the User 2026-12-04) */
/* LINK MODE, as with jank (the User 2026-12-05: "this worked perfectly with dn2 + jank"; jank's firmware/main/usb_lpmenu.c, its LINK part; the rules are
 * jank_dn2menu.h's jdm_*): while the FM-1 follows Link, the Digitone's PLAY / STOP ask the FM-1 (a LINK REQUEST) instead of starting / stopping it. A start is
 * answered PENDING with the time to Link's bar line (the Digitone blinks) and the FM-1's PLAY waits for that bar (clock_sync.c sync_local), its MIDI Start
 * reaching the Digitone there; the FM-1 already playing: a Start for the Digitone alone on the FM-1's next bar line (clock_out.c clko_host_go). A stop
 * stops the FM-1 (a start still waiting for its bar is called off), or, with nothing playing, the Digitone's own TRANSPORT STOP. Off when the FM-1 does not
 * follow Link: the Digitone's keys are its own again (lpd_session: the FM-1 follows them). jank's page on the Digitone's screen is not served here */
static struct jdm lpd_jdm;
static int lpd_link_leads(void)                  /* the FM-1 follows Link (Link has peers): its PLAY waits for the bar line */
{
#if FELUCCA_LINK
    return sy.src == MSRC_LINK;
#else
    return 0;
#endif
}
static int lpd_link_busy(void)                   /* the FM-1 plays, or a start waits for its bar line (jank's "the clock runs or waits") */
{
#if FELUCCA_LINK
    if (link_hop)
        return 1;
#endif
    return song.playing || transport_req == 1u;
}
static void lpd_link_init(void *ctx) { (void)ctx; jdm_init(&lpd_jdm); }
static void lpd_link_request(struct jdl *d, uint32_t t, const struct jdl_link_req *r)
{
    uint8_t sx[JLPD2_REQUEST_MAX];
    struct jdm_act a;
    int64_t ub = 0;
    int32_t mpb = 0;
    int known = lp_link_beat(&ub, &mpb);
    jdm_on_request(&lpd_jdm, r, t, lpd_link_leads(), lpd_link_busy(), jdm_ms_to_bar(known, ub, mpb, 4), &a);
    if (a.record)
        jlpd2_send(&lp.d2, sx, jdl_record(d, t, 1, sx, sizeof sx));
    jlpd2_send(&lp.d2, sx, jdl_link_mode(d, t, a.answer, a.ms, a.id, sx, sizeof sx));
    switch (a.session) {
    case JDM_SESSION_START:
        lu_transport(1);                         /* (following Link: on its next bar line) */
        break;
    case JDM_SESSION_USB_START:                  /* the FM-1 plays (or waits for its bar): the Digitone joins on a bar line */
        if (!song.playing)
            lu_transport(1);                     /* (still waiting: its own start brings the Digitone's) */
#if FELUCCA_MIDI_CLKOUT
        else
            clko_host_go = 1;
#endif
        break;
    case JDM_SESSION_STOP:
        if (song.playing)
            lu_transport(0);
        else
            transport_req = 2u;                  /* (a start waiting for its bar: called off, as the panel's STOP) */
        break;
    case JDM_SESSION_DN2_STOP:
        jlpd2_send(&lp.d2, sx, jdl_transport(d, t, JDL_TR_STOP, sx, sizeof sx));
        break;
    default:
        break;
    }
}
static void lpd_link_input(void *ctx, struct jdl *d, uint32_t t)
{
    struct jdl_link_req r;
    (void)ctx;
    if (jdl_take_link_request(d, &r))
        lpd_link_request(d, t, &r);
}
static void lpd_link_pump(void *ctx, struct jdl *d, uint32_t t, int live, int live_start)
{
    uint8_t sx[JLPD2_REQUEST_MAX];
    int op;
    (void)ctx;
    if (live_start)
        jdm_live_start(&lpd_jdm);
    if (!live || !d->link_ok)
        return;
    op = jdm_link_step(&lpd_jdm, t, lpd_link_leads(), lpd_link_busy(), d->p8_valid, d->p8.link_on);
    if (op != JDM_SEND_NONE && !jlpd2_try_sysex(&lp.d2, sx, jdl_link_mode(d, t, (uint8_t)op, 0, 0, sx, sizeof sx)))
        jdm_link_unsent(&lpd_jdm);               /* (no room: again at the next pass) */
}
static void lp_units_init(void)                  /* the FM-1 and the Digitone as the core's two units, once */
{
    static const struct jlpd2_io io = {NULL, lpd_room, lpd_send, lpd_session, lpd_peers, lpd_playing, lpd_playing, lpd_beat16,
                                       lpd_screen, lpd_link_init, lpd_link_input, lpd_link_pump, NULL};
    if (lp.units_init)
        return;
    lp.units_init = 1;
    jdm_init(&lpd_jdm);
    jlapp_init(&lp.dn2, &jlunit_dn2, jls_dn2_get(JLS_DN2_MAJOR));
    jlpd2_init(&lp.d2, &lp.dn2, &io);
    jlpd2_set_dac(&lp.d2, 1);                    /* (the FM-1 plays the Digitone's cue mix: LIVE ON says the DAC role with the note push) */
    jlsw_init(&lp.sw, &lp.app, "FM-1", &lp.dn2, "DIGITONE");
}
static void lp_dn2_rx(uint32_t pkt)              /* the platform: a packet from the Digitone (its SysEx: the live channel's answers) */
{
    const uint8_t p[4] = {(uint8_t)pkt, (uint8_t)(pkt >> 8), (uint8_t)(pkt >> 16), (uint8_t)(pkt >> 24)};
    if (lp.units_init && lp.dn2_up)
        (void)jlpd2_rx(&lp.d2, p, fm1_ms);
}
static void lp_unit_act(uint8_t unit, const struct jlapp_act *a)
{
    if (unit)
        lp_dn2_act(a);
    else
        lp_act(a);
}
#endif

/* ------------------------------------------------------------------ the platform's calls --- */
static int lp_name_ok(const char *name) { return name && name[0] && jlx_model_find(name) != NULL; }
static void lp_attach(const char *name)
{
    if (!lp.init) {
        lp.init = 1;
#if JLAPP_UNIT_RT
        jlapp_init(&lp.app, &jlunit_fm1, jls_get(JLS_MAJOR));
#if FELUCCA_LAUNCHPAD_DN2
        lp_units_init();
#endif
#else
        jlapp_init(&lp.app, jls_get(JLS_MAJOR));
#endif
    }
    lp.m = jlx_model_find(name);
    if (!lp.m)
        lp.m = &jlx_models[0];
    lp.app.no_vel = (uint8_t)!lp.m->velocity;
    lp.up = lp.programmer_pending = 1;
    lp.setup_pending = lp.tries = 0;
    lp.try_at = fm1_ms + LP_ATTACH_MS;
    lp.playing_seen = lp.scale_seen = lp.root_seen = 255;   /* (told at the first pass) */
    lp.out_r = lp.out_w;
    jlapp_set_dn2(&lp.app, 1);
    jlapp_set_live(&lp.app, JDL_LIVE, 1, 1);     /* (it plays, it can be read) */
    jlapp_set_mixer_writes(&lp.app, 1);
#if FELUCCA_DRUMS                                /* (a build without the drum track has 4 parts: jank's Digitone-style layout) */
    jlapp_set_lane_layout(&lp.app, 1);           /* (the User 2026-11-29: the drum pads' parts row and lanes, 4 tracks in Note mode: jank docs/launchpad.md "The parts and lanes layout") */
#endif
    jlapp_set_loop_unit(&lp.app, 1, 1, NSTEP, 1); /* (the sequencer loops a range of steps, a loop for each track: seq.c trk_loop; a clip can be lengthened up to NSTEP = 64 steps) */
    lu_tap(1);
#if FELUCCA_LAUNCHPAD_DN2
    {
        struct jlapp_act none[JLSW_ACTS_MAX];
        uint8_t unit;
        (void)jlsw_set_attached(&lp.sw, 1, lp.dn2_up, none, JLSW_ACTS_MAX, &unit);
        jlpd2_lpx_attach(&lp.d2);
    }
#endif
}
static void lp_detach(void)
{
    struct jlapp_act off[JLAPP_PADS + JLN_TRACKS + 1u];
    size_t i, n;
    if (!lp.up)
        return;
    lp.up = lp.programmer_pending = lp.setup_pending = 0;
    for (i = 0, n = jlapp_release_acts(&lp.app, off, sizeof off / sizeof off[0]); i < n; i++)
        lp_act(&off[i]);
#if FELUCCA_LAUNCHPAD_DN2
    for (i = 0, n = jlapp_release_acts(&lp.dn2, off, sizeof off / sizeof off[0]); i < n; i++)
        lp_dn2_act(&off[i]);
    jlpd2_lpx_detach(&lp.d2, fm1_ms);
#endif
    jlapp_set_dn2(&lp.app, 0);
    lp.out_r = lp.out_w;
    lu_all_off();
    lu_tap(0);
}
#if FELUCCA_LAUNCHPAD_DN2
static uint32_t lp_sess_presses, lp_scene_held;  /* Session presses, scene presses with Session held (a diagnostic) */
/* the switch's state (the console's usbh): bit 0..1 units attached, 2 the Digitone's in use, 3 Session held, 4 lp.dn2_up,
 * 5 units_init, 6 the Launchpad up; 16.. Session presses (low 8 bits), 24.. scene presses with Session held (low 8 bits) */
static uint32_t lp_switch_diag(void)
{
    return (uint32_t)lp.sw.attached[0] | (uint32_t)lp.sw.attached[1] << 1 | (uint32_t)(lp.sw.active != 0) << 2 |
           (uint32_t)(lp.sw.sess_held != 0) << 3 | (uint32_t)lp.dn2_up << 4 | (uint32_t)lp.units_init << 5 |
           (uint32_t)lp.up << 6 | (lp_sess_presses & 0xFFu) << 16 | (lp_scene_held & 0xFFu) << 24;
}
#endif
static void lp_in(uint32_t pkt)
{
    uint8_t p[4] = {(uint8_t)pkt, (uint8_t)(pkt >> 8), (uint8_t)(pkt >> 16), (uint8_t)(pkt >> 24)};
    struct jlapp_act acts[LP_ACTS_MAX];
    struct jlx_ev ev;
    uint32_t cin = p[0] & 0x0Fu;
    size_t i, made;
    int mode;
    if (!lp.up)
        return;
    if (jlx_programmer_ack(lp.m, p, &mode)) {   /* its answer to Programmer mode (or to the mode query) */
        if (mode && lp.programmer_pending)
            lp.programmer_pending = 0, lp.setup_pending = 1;
        else if (!mode && !lp.programmer_pending)   /* it fell into Live mode: Programmer mode again */
            lp.programmer_pending = 1, lp.tries = 0, lp.try_at = fm1_ms;
        return;
    }
    if ((cin != 0x8u && cin != 0x9u && cin != 0xBu) || !jlx_decode(lp.m, p + 1, &ev))   /* (Note Off, Note On, CC) */
        return;
    jlapp_tick(&lp.app, fm1_ms);
    lp_undo_news();
#if FELUCCA_LAUNCHPAD_DN2
    {
        uint8_t unit = 0;
        jlapp_tick(&lp.dn2, fm1_ms);
        if (ev.kind == JLX_TOP && ev.idx == BUTTON_SESSION_IDX && ev.value)
            lp_sess_presses++;                   /* (the console's usbh: the switch seen from here) */
        if (ev.kind == JLX_SIDE && ev.value && lp.sw.sess_held)
            lp_scene_held++;
        made = jlsw_on_lpx(&lp.sw, &ev, acts, LP_ACTS_MAX, &unit);
        for (i = 0; i < made; i++)
            lp_unit_act(unit, &acts[i]);
        if (jlsw_take_repaint(&lp.sw))
            jlx_forget(&lp.shown);               /* (the other unit's lights, all of them) */
    }
#else
    made = jlapp_on_lpx_acts(&lp.app, &ev, acts, JLAPP_ACTS_MAX);
    for (i = 0; i < made; i++)
        lp_act(&acts[i]);
#endif
    lp_messages();
}
static void lp_lights(uint32_t now)              /* the Launchpad's side: its mode, then the lights that changed */
{
    uint8_t b[4u * 24u];
    struct jlx_frame want;
    size_t n, room;
    if (lp.programmer_pending) {                 /* the whole message or none of it */
        if ((int32_t)(now - lp.try_at) < 0 || lp_room() < jlx_sysex(lp.m, lp.m->start, NULL) / 4u)
            return;
        lp_send(b, jlx_sysex(lp.m, lp.m->start, b));
        lp.try_at = now + LP_ACK_MS;
        if (!lp.m->ack || ++lp.tries >= LP_ACK_TRIES)   /* it answers nothing, or never answered: the setup and the lights go anyway */
            lp.programmer_pending = 0, lp.setup_pending = 1;
        return;
    }
    if (lp.setup_pending) {
        if (lp_room() < jlx_sysex(lp.m, lp.m->setup, NULL) / 4u)
            return;
        lp_send(b, jlx_sysex(lp.m, lp.m->setup, b));
        lp.setup_pending = 0;
        jlx_forget(&lp.shown);
        lp.settle_at = now + LP_SETTLE_MS;
        lp.refresh_at = lp.settle_at + LP_REFRESH_MS;
        return;
    }
    if ((int32_t)(now - lp.settle_at) < 0 || lp.out_r != lp.out_w)
        return;                                  /* (the next lights when the last ones went) */
    if ((int32_t)(now - lp.refresh_at) >= 0) {   /* every light again, and which mode is it in? */
        jlx_forget(&lp.shown);
        lp.refresh_at = now + LP_REFRESH_MS;
        if ((n = jlx_sysex(lp.m, lp.m->query, b)) != 0) {
            lp_send(b, n);
            return;
        }
    }
#if FELUCCA_LAUNCHPAD_DN2
    jlsw_frame(&lp.sw, &want);                   /* (the unit in use; scenes 1 and 2 lit while Session is held) */
#else
    jlapp_frame(&lp.app, &want);
#endif
    while ((room = lp_room()) != 0u) {           /* as many lights as the ring holds, not one bulk packet's 16: the unit's pass comes once in a frame (16 ms and more), jank's own task many times a ms, */
        n = jlx_diff(lp.m, &lp.shown, &want, b, room < LP_BATCH ? room : LP_BATCH);   /* so 16 a pass made a repaint (a mode, a track, a page) four passes long */
        if (!n)
            break;
        lp_send(b, 4u * n);
    }
}
static void lp_step(uint32_t now)
{
    struct jlapp_act slides[JLMX_SLIDES];
    size_t i, made;
    if (lu.nheld)
        lu_flush();                              /* (an off the ring had no room for: again) */
#if FELUCCA_LAUNCHPAD_DN2
    if (lp.units_init && lp.dn2_up) {            /* (the Digitone's live control, with or without the Launchpad) */
        jlpd2_pump(&lp.d2, now);
        jlpd2_deliver_messages(&lp.d2, now);
    }
#endif
    if (!lp.up)
        return;
    jlapp_tick(&lp.app, now);
    lp_news(now);
    made = jlapp_pump_acts(&lp.app, slides, JLMX_SLIDES);   /* the mixer's slow faders */
    for (i = 0; i < made; i++)
        lp_act(&slides[i]);
#if FELUCCA_LAUNCHPAD_DN2
    jlapp_tick(&lp.dn2, now);
    made = jlapp_pump_acts(&lp.dn2, slides, JLMX_SLIDES);
    for (i = 0; i < made; i++)
        lp_dn2_act(&slides[i]);
#endif
    lp_messages();
    lp_lights(now);
}
#if FELUCCA_LAUNCHPAD_DN2
static void lp_dn2_present(int on)               /* the platform: the Digitone came (1) or went (0) on the USB host */
{
    struct jlapp_act none[JLSW_ACTS_MAX];
    uint8_t unit;
    lp_units_init();
    if (lp.dn2_up == (uint8_t)(on != 0))
        return;
    lp.dn2_up = (uint8_t)(on != 0);
    if (lp.dn2_up)
        jlpd2_dn2_attach(&lp.d2);
    else
        jlpd2_dn2_detach(&lp.d2);
    (void)jlsw_set_attached(&lp.sw, 1, lp.dn2_up, none, JLSW_ACTS_MAX, &unit);   /* (gone while in use: back to the FM-1; its ends have nobody to play them) */
}
#endif
static int lp_out(uint32_t *pkt)
{
    if (lp.out_r == lp.out_w)
        return 0;
    *pkt = lp.out[lp.out_r++ % LP_OUT];
    return 1;
}
#endif
