/* SPDX-License-Identifier: GPL-3.0-only */
/* The Launchpad's Digitone II side (jank_lpdn2.h). */
#include "jank_lpstr.h"                 /* (memset: no <string.h> on the FM-1) */
#include "jank_lpdn2.h"

#if JLPD2_DIAG
#define DG(stmt)                       \
    do {                               \
        struct jhd *dg = p->diag;      \
        stmt;                          \
    } while (0)
#else
#define DG(stmt) \
    do {         \
    } while (0)
#endif

#define STEP_AFTER_WRITE_MS 60u        /* a STEP / LOOP write is read back this long after it (once) */
#define SCALE_POLL_MS 1000u            /* the Digitone's scale, every second: the header and one short name, about 20 bytes of data */
#define STEP_URGENT_MS 60u             /* the step pages right after a track or page switch, until they are in (at most STEP_URGENT_TRIES reads, then back to the slow rate) */
#define STEP_URGENT_TRIES 6u
#define STEP_STALE_MS 100u             /* a pushed note on a step the page shows empty re-reads the pages, at most this often */
#define STEP_READ_MS 1000u             /* (slow fallback) a step mode reads its two pages this often (each answer is 104 data bytes); a press shows at once, the next read confirms it */
#define RH_SCAN_MS 400u                /* a Record hold's scan of the track's pages (the clear waits for it) */
#define SESSION_REQS_MAX 5u            /* the Session page's requests in one pass: at most the chain, the playing bank, the PATTERN read and one bank again (jlss_due) */
#define TR_READ_MS 500u                /* the Digitone's transport is read this often while it leads and its status does not carry it (protocol < 7) */

#if JLPD2_DIAG
void jlpd2_init(struct jlpd2 *p, struct jlapp *app, const struct jlpd2_io *io, struct jhd *diag)
#else
void jlpd2_init(struct jlpd2 *p, struct jlapp *app, const struct jlpd2_io *io)
#endif
{
    memset(p, 0, sizeof *p);
    p->app = app;
    p->io = *io;
#if JLPD2_DIAG
    p->diag = diag;
#endif
    jlapp_set_dn2(app, 0);             /* no Digitone yet: the Launchpad stays dark until it comes */
    jlo_init(&p->out);
    jdl_init(&p->jdl);
    jd2_sx_init(&p->sx);
}

void jlpd2_drain(struct jlpd2 *p)
{
    uint8_t out[4 * JLPD2_BATCH];
    size_t room, n;
    if (!p->dn2_up)
        return;
    room = p->io.room(p->io.ctx);
    if (room <= JLPD2_RESERVE)
        return;
    n = jlo_drain(&p->out, room - JLPD2_RESERVE < JLPD2_BATCH ? room - JLPD2_RESERVE : JLPD2_BATCH, out);
    if (n)
        p->io.send(p->io.ctx, out, 4u * n);
}

/* all of it or none: a cut SysEx would leave the Digitone's parser waiting for an end */
int jlpd2_try_sysex(struct jlpd2 *p, const uint8_t *sx, size_t n)
{
    uint8_t pk[4];
    if (!p->dn2_up || !n || JD2_SYSEX_PACKETS(n) > JLO_PACKETS - jlo_count(&p->out))
        return 0;
    DG(dg->live_asked++);
    for (size_t k = 0; jd2_sysex_packet(JLPD2_CABLE, sx, n, k, pk); k++)   /* a packet at a time: no buffer for a long one (a JANK PAGE is up to 91 packets) */
        jlo_push(&p->out, pk);         /* (room for every packet was checked above) */
    jlpd2_drain(p);
    return 1;
}

/* with no Digitone there is nobody to play and it is dropped */
void jlpd2_send(struct jlpd2 *p, const uint8_t *sx, size_t n)
{
    if (p->dn2_up && n && !jlpd2_try_sysex(p, sx, n))
        DG(dg->live_dropped++);
}

/* what the host's session must do because the Digitone's own keys started / stopped it while Link leads (jank_lptrans.h) */
static void jlpd2_follow_dn2(struct jlpd2 *p, int req)
{
    if (req == JLTR_NO_REQUEST)
        return;
    p->io.session(p->io.ctx, req ? JLPD2_SESSION_START : JLPD2_SESSION_STOP);
    DG(dg->tr_follows++);
}

/* the host's clock sent a MIDI Stop: while Link leads, the Digitone it reached is PAUSED by it; TRANSPORT STOP follows JLTR_STOP_FOLLOW_MS later so it ends stopped, as its
 * own STOP key (owner 2026-11-25; jank_lptrans.h jltr_stop_follows) */
static void jlpd2_stop_follow(struct jlpd2 *p, uint32_t t, int live)
{
    uint8_t sx[JLPD2_REQUEST_MAX];
    int playing = p->io.clock_playing(p->io.ctx);
    if (p->clock_was_playing && !playing) {
        p->stop_pending = 1;
        p->stop_ms = t;
    }
    if (playing)
        p->stop_pending = 0;
    p->clock_was_playing = (uint8_t)(playing != 0);
    if (p->stop_pending && t - p->stop_ms >= JLTR_STOP_FOLLOW_MS) {
        size_t n = 0;
        p->stop_pending = 0;
        if (jltr_stop_follows(&p->app->tr, live))
            n = jdl_transport(&p->jdl, t, JDL_TR_STOP, sx, sizeof sx);
        DG(dg->tr_stop_follows += n != 0);
        jlpd2_send(p, sx, n);
    }
}

static void jlpd2_kick(struct jlpd2 *p, uint32_t t, size_t n)
{
    if (!n)
        return;
    p->kick_at = t + STEP_AFTER_WRITE_MS;
    p->kick_on = 1;
}

/* the pads: notes, the track's default note, the track select */
static size_t jlpd2_act_play(struct jlpd2 *p, const struct jlapp_act *act, uint32_t t, uint8_t *sx, size_t cap)
{
    size_t n = 0;
    switch (act->kind) {
    case JLAPP_ACT_NOTE_ON:
        n = jdl_play(&p->jdl, t, act->track, JDL_PLAY_ON, act->note, act->vel, sx, cap);
        break;
    case JLAPP_ACT_NOTE_OFF:
        n = jdl_play(&p->jdl, t, act->track, JDL_PLAY_OFF, act->note, 0, sx, cap);
        break;
    case JLAPP_ACT_TRACK_ON:           /* the track's own default note */
        n = jdl_play(&p->jdl, t, act->track, JDL_PLAY_DEFAULT, 0, 0, sx, cap);
        break;
    case JLAPP_ACT_TRACK_OFF:          /* note 255: the track's own default note again */
        n = jdl_play(&p->jdl, t, act->track, JDL_PLAY_OFF, 255, 0, sx, cap);
        break;
    default:                           /* JLAPP_ACT_SELECT */
        n = jdl_track(&p->jdl, t, act->track, sx, cap);
        DG(dg->live_selects += n != 0);
        return n;
    }
    DG(dg->live_plays += n != 0);
    return n;
}

/* the step modes: a trig, its mute, the division, the loop */
static size_t jlpd2_act_step(struct jlpd2 *p, const struct jlapp_act *act, uint32_t t, uint8_t *sx, size_t cap)
{
    size_t n = 0;
    switch (act->kind) {
    case JLAPP_ACT_STEP:               /* a trig set or cleared, a note set, a note added to the chord (the Digitone's STEP; a chord op's len is the core's undo flag, not the wire's) */
        n = jdl_step_edit(&p->jdl, t, act->track, act->step, (enum jdl_step_op)act->op, act->note, act->vel, act->op >= JDL_STEP_ADD ? 255u : act->len, sx, cap);
        DG(dg->live_edits += n != 0);
        jlpd2_kick(p, t, n);
        break;
    case JLAPP_ACT_STEP_MUTE:          /* Mute held + a step pad: that step's trig mute (STEP MUTE, 75), read back like a STEP write */
        n = jdl_step_mute(&p->jdl, t, act->track, act->step, act->op, sx, cap);
        DG(dg->live_edits += n != 0);
        jlpd2_kick(p, t, n);
        break;
    case JLAPP_ACT_GRID:               /* scene 3: the track's step division (GRID SPEED, 73). Its answer still shows the old value: read back a little later */
        n = jdl_grid_set(&p->jdl, t, act->track, act->note, sx, cap);
        if (n) {
            p->grid_at = t + STEP_AFTER_WRITE_MS;
            p->grid_on = 1;
            p->grid_track = act->track;
        }
        break;
    default:                           /* JLAPP_ACT_LOOP (v2, in steps): first the pattern's new length when the range reaches past it (LENGTH, 69), then the loop (LOOP, 68) */
        if (act->len)
            jlpd2_send(p, sx, jdl_length(&p->jdl, t, act->op ? act->track : JDL_LENGTH_ALL, act->len, sx, cap));
        n = jdl_loop(&p->jdl, t, act->note, act->vel, sx, cap);
        jlpd2_kick(p, t, n);
        break;
    }
    return n;
}

/* the mixer, the scale, Record, Delete */
static size_t jlpd2_act_mix(struct jlpd2 *p, const struct jlapp_act *act, uint32_t t, uint8_t *sx, size_t cap)
{
    size_t n = 0;
    switch (act->kind) {
    case JLAPP_ACT_SCALE:              /* the Launchpad's scale or key: the Digitone follows (SCALE SET, stage 6) */
        n = jdl_scale_set(&p->jdl, t, act->note, act->vel, sx, cap);
        DG(dg->live_scale_sets += n != 0);
        break;
    case JLAPP_ACT_MIX:                /* a mixer fader (MIXER SET, stage 6) */
        n = jdl_mixer_set(&p->jdl, t, act->track, (enum jdl_mix_param)act->op, act->vel, sx, cap);
        DG(dg->live_mixer_sets += n != 0);
        break;
    case JLAPP_ACT_MUTE:               /* a mute column: the whole new mask (MUTE SET, stage 6; a solo, op 1, never goes to a Digitone: jdl_mute_set sends nothing) */
        n = jdl_mute_set(&p->jdl, t, act->op, (uint16_t)(act->note | ((unsigned)act->step << 8)), sx, cap);
        DG(dg->live_mixer_sets += n != 0);
        break;
    case JLAPP_ACT_CUE:                /* a cue pad of the mixer, or scene 7 held + a track pad: the whole cue mask (CUE SET, 76, protocol 14 only) */
        n = jdl_cue_set(&p->jdl, t, act->vel, (uint16_t)(act->note | ((unsigned)act->step << 8)), sx, cap);
        DG(dg->live_mixer_sets += n != 0);
        break;
    case JLAPP_ACT_RECORD:             /* the Record button: the Digitone's own live record (RECORD, 58) */
        n = jdl_record(&p->jdl, t, act->vel ? 1u : 0u, sx, cap);
        break;
    default:                           /* JLAPP_ACT_ERASE: the Delete button held / let go: the Digitone erases that track's steps on its own playhead (LIVE ERASE) */
        n = jdl_erase(&p->jdl, t, act->vel ? (uint16_t)(1u << act->track) : 0u, sx, cap);
        break;
    }
    return n;
}

/* the Session page and the transport */
static size_t jlpd2_act_session(struct jlpd2 *p, const struct jlapp_act *act, uint32_t t, uint8_t *sx, size_t cap)
{
    size_t n = 0, k;
    const uint8_t *list;
    switch (act->kind) {
    case JLAPP_ACT_PATTERN:            /* a Session page pad: the Digitone cues that pattern (PATTERN, 60) */
        n = jdl_pattern(&p->jdl, t, act->note, act->vel, sx, cap);
        DG(dg->live_pat_cues += n != 0);
        break;
    case JLAPP_ACT_TRANSPORT:          /* the host starts / stops its session (it may wait for its bridge; this task must not) */
        p->io.session(p->io.ctx, JLPD2_SESSION_TOGGLE);
        break;
    case JLAPP_ACT_DN2_TRANSPORT:      /* the Digitone leads (no peers): its own PLAY / STOP (TRANSPORT, 61); the host's session and clock are not touched */
        n = jdl_transport(&p->jdl, t, act->vel, sx, cap);
        DG(dg->tr_sent += n != 0);
        break;
    default:                           /* JLAPP_ACT_CHAIN: the Session page's chain (CHAIN, 59): SET the list built, or CLEAR; its own buffer */
        list = jlapp_chain_list(p->app, &k);
        k = act->vel == JDL_CHAIN_SET ? jdl_chain_set(&p->jdl, t, list, k, p->big, sizeof p->big) : jdl_chain_clear(&p->jdl, t, p->big, sizeof p->big);
        DG(dg->chain_sent += k != 0);
        jlpd2_send(p, p->big, k);
        break;
    }
    return n;
}

/* always live control (SysEx), never a MIDI channel. A request that cannot be made (live control is not on any more) is dropped: the Digitone ends the notes of a lapsed
 * lease itself */
void jlpd2_act(struct jlpd2 *p, const struct jlapp_act *act, uint32_t t)
{
    uint8_t sx[JLPD2_REQUEST_MAX];
    size_t n = 0;
    switch (act->kind) {
    case JLAPP_ACT_NOTE_ON:
    case JLAPP_ACT_NOTE_OFF:
    case JLAPP_ACT_TRACK_ON:
    case JLAPP_ACT_TRACK_OFF:
    case JLAPP_ACT_SELECT:
        n = jlpd2_act_play(p, act, t, sx, sizeof sx);
        break;
    case JLAPP_ACT_STEP:
    case JLAPP_ACT_STEP_MUTE:
    case JLAPP_ACT_GRID:
    case JLAPP_ACT_LOOP:
        n = jlpd2_act_step(p, act, t, sx, sizeof sx);
        break;
    case JLAPP_ACT_SCALE:
    case JLAPP_ACT_MIX:
    case JLAPP_ACT_MUTE:
    case JLAPP_ACT_CUE:
    case JLAPP_ACT_RECORD:
    case JLAPP_ACT_ERASE:
        n = jlpd2_act_mix(p, act, t, sx, sizeof sx);
        break;
    case JLAPP_ACT_PATTERN:
    case JLAPP_ACT_TRANSPORT:
    case JLAPP_ACT_DN2_TRANSPORT:
    case JLAPP_ACT_CHAIN:
        n = jlpd2_act_session(p, act, t, sx, sizeof sx);
        break;
    default:
        return;
    }
    jlpd2_send(p, sx, n);
}

#if JLPD2_DIAG
/* the Digitone's own counters and live control's state, for Jank's diag */
static void jlpd2_sync_diag(struct jlpd2 *p, int peers)
{
    struct jhd *dg = p->diag;
    const struct jdl *d = &p->jdl;
    dg->live_state = d->state;
    dg->live_play = d->play_ok;
    dg->dn2_proto = d->st.valid ? d->st.proto : 0;   /* the Digitone's own counters, to tell where a missing push is lost */
    dg->dn2_push = d->st.push;
    dg->dn2_lease = d->st.lease;
    dg->dn2_made = d->st.made;
    dg->dn2_sent = d->st.sent;
    dg->dn2_lost = d->st.lost;
    dg->dn2_dropped = d->st.dropped;
    dg->dn2_pushmsgs = d->st.msgs;
    dg->dn2_waited = d->st.waited;     /* passes the Digitone held a push for room in its USB ring */
    dg->live_msg_ok = d->msg_ok;
    memcpy(dg->rate_cls, d->stat.cls, sizeof dg->rate_cls);   /* the request rate (hostdiag_rate) */
    memcpy(dg->rate_st, d->stat.st, sizeof dg->rate_st);
    dg->rate_tmo = d->stat.timeouts;
    dg->rate_last = d->stat.last;
    dg->rate_peak = d->stat.peak;
    dg->rate_10x10 = jdl_stat_mean10x10(&d->stat);
    dg->tr_ok = d->transport_ok;
    dg->chain_ok = d->chain_ok;
    dg->tr_peers = (uint8_t)(peers != 0);
    dg->pat_reads_ok = d->patterns_ok;
    dg->pat_cue_ok = d->pattern_ok;
    dg->scale_ok = d->scale_ok;
    dg->scale_set_ok = d->scale_set_ok;
    dg->live_step_busy = d->step_busy;
    dg->live_step_refused = d->step_refused;
}
#endif

/* what live control is now, for the pad logic (what a press can do, what the lights go by, whether FOLLOW can run) */
static void jlpd2_sync_live(struct jlpd2 *p)
{
    struct jlapp *a = p->app;
    const struct jdl *d = &p->jdl;
    int peers = p->io.peers(p->io.ctx);
#if JLPD2_DIAG
    jlpd2_sync_diag(p, peers);
#endif
    jlapp_set_mixer_writes(a, d->mix_set_ok);
    jlapp_set_record(a, d->record_ok, d->st.rec_valid, d->st.rec_bits, d->record_busy);
#if JLAPP_HAS_RH_OWN
    jlapp_set_step_busy(a, d->step_busy);   /* Record held: the clear's STEP writes the Digitone refused (queue full) go again */
#endif
    jlapp_set_patterns(a, d->patterns_ok, d->pattern_ok);
    jlapp_set_stage8(a, d->transport_ok, d->chain_ok);
    jlapp_set_chord_add(a, d->chord_ok);   /* (STEP ops 3 / 4: a Digitone build without them refuses once, then a hold takes its first key as one note) */
    jlapp_set_grid_ok(a, d->grid_ok);  /* (GRID SPEED, 73: a build without it leaves scene 3 dark) */
    jlapp_set_step_mute(a, d->mute_ok);   /* (STEP MUTE, 75: a build without it says NO STEP MUTE) */
    jlapp_set_step_notes(a, d->notes_ok);   /* (STEP NOTES, 74: the chord gesture reads the held step's notes) */
    jlapp_set_cue_multi(a, jdl_cue_multi_ok(d));   /* (CUE SET with several bits: a build before the multi-track cue refuses it once, the cue then moves from track to track) */
    jlapp_set_chord_refused(a, d->chord_full);   /* (a Digitone that has them refused one as a full chord: CHORD FULL) */
    jlapp_set_loop_unit(a, d->loop_ok, 0, JDL_STEPS_MAX, d->length_ok);   /* (the Digitone's loop is one for the whole pattern; its patterns reach 128 steps, LENGTH lengthens them) */
    jlapp_set_loop_whole(a, 1);        /* (its page-set routine plays a range wrongly unless the steps divide the length) */
    jlapp_set_peers(a, peers);
    p->dn2_leads = (uint8_t)jlapp_dn2_leads(a);
    jlapp_set_live(a, d->state, d->play_ok, jdl_can_read_track(d));
}

void jlpd2_deliver_messages(struct jlpd2 *p, uint32_t t)
{
    char m[JLAPP_MSG_MAX];
    uint8_t sx[JLPD2_REQUEST_MAX];
    size_t n;
    if (!jlapp_take_message(p->app, m, sizeof m))
        return;
    DG(dg->live_msgs++);
    if (p->io.screen && p->io.screen(p->io.ctx, m))
        return;
    n = jdl_message(&p->jdl, t, m, 0, sx, sizeof sx);   /* duration 0: the Digitone's own second (a build without MESSAGE refuses once, and nothing more is sent) */
    DG(dg->live_msgs_sent += n != 0);
    jlpd2_send(p, sx, n);
}

/* the step modes' answers: FOLLOW's track, a page, the division, the held step's notes, the loop */
static void jlpd2_take_steps(struct jlpd2 *p, uint32_t t)
{
    struct jlapp *a = p->app;
    struct jdl_grid grid;
    uint8_t start, len;
    int track = jdl_take_active(&p->jdl);
    jlapp_tick(a, t);
    if (track >= 0)
        jlapp_on_active_track(a, (unsigned)track);
    if (jdl_take_page(&p->jdl, &p->r.page))
        jlapp_on_page(a, &p->r.page);
    if (jdl_take_grid(&p->jdl, &grid))   /* (the answer to a SET shows the old one and is not taken) */
        jlapp_on_grid(a, grid.track, grid.grid, grid.mode);
    if (jdl_take_step_notes(&p->jdl, &p->r.snotes))
        jlapp_on_step_notes(a, &p->r.snotes);
    if (jdl_take_loop(&p->jdl, &start, &len))
        jlapp_on_loop(a, start, len);
    if (jdl_take_mixer(&p->jdl, &p->r.mixer))   /* the mixer screen: the faders follow the Digitone's values */
        jlapp_on_mixer(a, &p->r.mixer);
}

/* the Session page's and the transport's answers, and the scale */
static void jlpd2_take_session(struct jlpd2 *p)
{
    struct jlapp *a = p->app;
    struct jdl_live7 l7;
    struct jdl_pattern cue;
    struct jdl_scale scale;
    int tr;
    if (jdl_take_patterns(&p->jdl, &p->r.bank)) {   /* a bank's patterns, and the playing one */
        jlapp_on_patterns(a, &p->r.bank);
        DG(dg->dn2_pattern = p->r.bank.playing);
    }
    tr = jdl_take_transport(&p->jdl);
    if (tr >= 0) {                     /* TRANSPORT's answer: the Digitone's transport (stage 8) */
        DG(dg->dn2_tr = (uint8_t)tr);
        jlpd2_follow_dn2(p, jlapp_on_dn2_transport(a, tr));
    }
    if (jdl_take_live7(&p->jdl, &l7)) {   /* a protocol-7 status: its transport, the playing and next patterns, the chain's count */
        DG(dg->dn2_tr = l7.transport; dg->dn2_pattern = l7.playing);
        jlpd2_follow_dn2(p, jlapp_on_live7(a, &l7));
    }
    if (jdl_take_chain(&p->jdl, &p->r.chain))
        jlapp_on_chain(a, &p->r.chain);
    if (jdl_take_pattern(&p->jdl, &cue)) {   /* the playing and the next pattern (PATTERN, 60) */
        jlapp_on_pattern(a, &cue);
        DG(dg->dn2_pattern = cue.playing);
    }
    if (jdl_take_scale(&p->jdl, &scale)) {   /* the Digitone's scale (and, from protocol 5, its root): the Launchpad follows when it changes */
        jlapp_on_dn2_scale(a, scale.index, scale.has_root, scale.root);
        DG(dg->dn2_scale = scale.index; dg->dn2_root = scale.root; dg->dn2_root_known = scale.has_root);
    }
}

/* a whole SysEx from the Digitone: an answer to a live-control request (moves its state), or the push of the notes it is playing (lights) */
static enum jdl_in jlpd2_dn2_sysex(struct jlpd2 *p, uint32_t t)
{
    size_t count;
    enum jdl_in k = jdl_input(&p->jdl, p->sx.buf, p->sx.n, p->notes, &count);
    if (k == JDL_IN_REPLY) {
        DG(dg->live_replies++);
        jlpd2_take_steps(p, t);
        jlpd2_take_session(p);
    } else if (k == JDL_IN_IGNORED) {
        DG(dg->live_ignored++; dg->live_ign_len = (uint16_t)p->sx.n);
    } else if (k == JDL_IN_PUSH) {
        DG(dg->live_pushes++; dg->live_notes += (uint32_t)count);
        jlapp_tick(p->app, t);
        jlapp_on_push(p->app, p->notes, count);
    }
    if (p->io.menu_input)
        p->io.menu_input(p->io.ctx, &p->jdl, t);   /* stage 9: the keys, OPEN, a LINK REQUEST */
    jlpd2_sync_live(p);
    if (p->io.menu_sync)
        p->io.menu_sync(p->io.ctx, &p->jdl);
    return k;
}

int jlpd2_rx(struct jlpd2 *p, const uint8_t pkt[4], uint32_t t)
{
    int k = -1;
    DG(dg->dn2_msgs++);
    if (jd2_sx_feed(&p->sx, pkt))      /* the Digitone's SysEx; of its MIDI only the real-time bytes below (no channel, no notes) */
        k = (int)jlpd2_dn2_sysex(p, t);
    if ((pkt[0] & 0x0Fu) == 0x0Fu) {   /* a single real-time byte: Start, Continue, Stop, clock: the step modes' playhead follows the Digitone's transport */
        jlapp_tick(p->app, t);
        jlapp_on_dn2_rt(p->app, pkt[1]);
    }
    return k;
}

static void jlpd2_menu_reset(struct jlpd2 *p)
{
    if (p->io.menu_init)
        p->io.menu_init(p->io.ctx);    /* (the JANK page: the Digitone says again whether it is open) */
    if (p->io.menu_sync)
        p->io.menu_sync(p->io.ctx, &p->jdl);
}

void jlpd2_dn2_attach(struct jlpd2 *p)
{
    p->dn2_up = 1;
    DG(dg->dn2_up = 1);
    jlapp_set_dn2(p->app, 1);
    jlo_clear(&p->out);
    jdl_restart(&p->jdl);              /* live control is asked for afresh (jlpd2_pump) */
    jlpd2_menu_reset(p);
    jd2_sx_init(&p->sx);
}

void jlpd2_dn2_detach(struct jlpd2 *p)
{
    p->dn2_up = 0;
    DG(dg->dn2_up = 0);
    jlapp_set_dn2(p->app, 0);          /* the Launchpad goes dark (owner 2026-11-25) */
    jlo_clear(&p->out);
    jdl_init(&p->jdl);
    if (p->io.menu_init)
        p->io.menu_init(p->io.ctx);
    jlpd2_sync_live(p);
    if (p->io.menu_sync)
        p->io.menu_sync(p->io.ctx, &p->jdl);
    p->was_live = 0;
    memset(p->app->recent, 0, sizeof p->app->recent);
    p->app->track_held = 0;
}

void jlpd2_lpx_attach(struct jlpd2 *p)
{
    p->lpx_up = 1;
    jdl_restart(&p->jdl);              /* live control is asked afresh with the note push (what the Digitone said of its protocol is kept) */
    jlpd2_menu_reset(p);
    p->was_live = 0;
}

void jlpd2_lpx_detach(struct jlpd2 *p, uint32_t t)
{
    struct jlapp_act off[JLAPP_PADS + JLN_TRACKS + 1u];   /* (+ the Delete button's end) */
    size_t n;
    p->lpx_up = 0;
    jdl_reask(&p->jdl);                /* live control is asked again without the note push (a Digitone of protocol 15 or later: as the DAC's) */
    n = jlapp_release_acts(p->app, off, sizeof off / sizeof off[0]);   /* its pads that were down end their notes: nothing stays sounding on the Digitone */
    for (size_t i = 0; i < n; i++)
        jlpd2_act(p, &off[i], t);
}

void jlpd2_set_dac(struct jlpd2 *p, int on)
{
    p->dac = (uint8_t)(on != 0);
    jdl_want_dac(&p->jdl, p->dac);
}

void jlpd2_set_dacvol(struct jlpd2 *p, int on)
{
    p->dacvol = (uint8_t)(on != 0);
    jdl_want_dacvol(&p->jdl, p->dacvol);
}

/* live control's own: asked for and kept, the first requests of a connection, the transport rule */
static int jlpd2_pump_live(struct jlpd2 *p, uint32_t t, uint8_t *sx, size_t cap)
{
    size_t n;
    int live;
    jdl_want_push(&p->jdl, p->lpx_up);
    jdl_want_dac(&p->jdl, p->dac);     /* (jdl_restart turns it off: the host's word holds) */
    jdl_want_dacvol(&p->jdl, p->dacvol);
    jlpd2_send(p, sx, jdl_poll(&p->jdl, t, sx, cap));
    live = jdl_is_live(&p->jdl);
    jlpd2_sync_live(p);
    if (live && !p->was_live && p->lpx_up) {   /* (a Launchpad that comes later starts live control afresh: jlpd2_lpx_attach) */
        n = jdl_track(&p->jdl, t, p->app->n.track, sx, cap);
        DG(dg->live_selects += n != 0);
        jlpd2_send(p, sx, n);
    }
    if (live && p->lpx_up) {           /* once per connection: does this Digitone have PLAY? known before the first press */
        n = jdl_probe_play(&p->jdl, t, sx, cap);
        DG(dg->live_plays += n != 0);
        jlpd2_send(p, sx, n);
        jlpd2_send(p, sx, jdl_probe_grid(&p->jdl, t, p->app->n.track, sx, cap));   /* ... GRID SPEED (73): the dn2-wishes lpcmd commands, and the division */
    }
    if (live) {                        /* ... and TRANSPORT (stage 8): who leads is known before the first start / stop */
        n = jdl_probe_transport(&p->jdl, t, sx, cap);
        DG(dg->tr_sent += n != 0);
        jlpd2_send(p, sx, n);
    }
    if (p->io.menu_pump)
        p->io.menu_pump(p->io.ctx, &p->jdl, t, live, live && !p->was_live);   /* stage 9: the JANK page, LINK MODE */
    jlapp_tick(p->app, t);
    p->was_live = (uint8_t)live;
    jlapp_set_transport(p->app, p->io.playing(p->io.ctx));   /* the start / stop scene button's light, and the lower quadrant's rule */
    jlpd2_stop_follow(p, t, live);
    return live;
}

/* a step mode: the pages on the top rows, of the current track. Nothing waits on a timer for what the User did or the Digitone pushed: a track or page switch reads at once
 * (then every STEP_URGENT_MS, STEP_URGENT_TRIES times, until the pages are in: a Digitone that never answers must not be asked 16 times a second); a STEP / LOOP write is read
 * back STEP_AFTER_WRITE_MS later; a pushed note on a step the page shows empty reads at once, at most every STEP_STALE_MS; else STEP_READ_MS is only the slow fallback */
static void jlpd2_pump_pages(struct jlpd2 *p, uint32_t t, int live, uint8_t *sx, size_t cap)
{
    struct jlapp *a = p->app;
    int urgent = jlapp_step_urgent(a), due = 0;
    unsigned chg = live ? jdl_take_changes(&p->jdl) : 0u;   /* protocol 11: what the last statuses showed changed */
    if (a->step.pages_ms != p->seen_pages_ms) {   /* a page came: the urgent reads have worked */
        p->seen_pages_ms = a->step.pages_ms;
        p->urgent_tries = 0;
    }
    p->chg_mix |= (uint8_t)((chg & JDL_CHG_MIX) != 0u);
    if (chg & JDL_CHG_STEPS)
        due = 1;                       /* a Digitone-side edit: read at once, no timer */
    if (live && jlapp_step_stale(a) && t - p->stale_ms >= STEP_STALE_MS) {
        p->stale_ms = t;
        due = 1;
    }
    if (p->kick_on && (int32_t)(t - p->kick_at) >= 0) {
        p->kick_on = 0;
        due = 1;
    }
    if (urgent && p->urgent_tries < STEP_URGENT_TRIES && (!p->was_urgent || t - p->page_ms >= STEP_URGENT_MS))
        due = 1;
    if (t - p->page_ms >= jdl_fallback_ms(&p->jdl, STEP_READ_MS, JDL_STEPS_FALLBACK_MS))
        due = 1;
#if JLAPP_HAS_RH_OWN
    if (!JLU_RECHOLD_UNIT(a) && (a->rh_state == JLAPP_RH_RING || a->rh_state == JLAPP_RH_CLEARING) && t - p->page_ms >= RH_SCAN_MS)
        due = 1;                       /* a Record hold's scan of the track's pages (the clear waits for it) */
#endif
    p->was_urgent = (uint8_t)urgent;
    if (live && due) {
        uint8_t pages[JLST_WANT_MAX];
        size_t k = jlapp_step_wanted(a, pages);
        size_t n;
        if (urgent)
            p->urgent_tries++;
        for (size_t i = 0; i < k; i++) {
            n = jdl_steps_read(&p->jdl, t, a->n.track, pages[i], sx, cap);
            DG(dg->live_pagereads += n != 0);
            jlpd2_send(p, sx, n);
        }
        p->page_ms = t;
    }
}

/* the track's division (read back after a press, once after a track switch in per-track mode: never periodic) and the chord gesture's held step (STEP NOTES, 74) */
static void jlpd2_pump_grid(struct jlpd2 *p, uint32_t t, int live, uint8_t *sx, size_t cap)
{
    uint8_t gt, nt, ns;
    if (!live)
        return;
    if (p->grid_on && (int32_t)(t - p->grid_at) >= 0) {
        p->grid_on = 0;
        jlpd2_send(p, sx, jdl_grid_read(&p->jdl, t, p->grid_track, sx, cap));
    } else if (jlapp_grid_due(p->app, &gt)) {
        jlpd2_send(p, sx, jdl_grid_read(&p->jdl, t, gt, sx, cap));
    }
    if (jlapp_step_notes_due(p->app, &nt, &ns))
        jlpd2_send(p, sx, jdl_step_notes_read(&p->jdl, t, nt, ns, sx, cap));
}

/* FOLLOW, the mixer (the screen, or Mute and Solo's masks: 106 bytes every 300 ms; protocol 11 / 12: on its counters, with the 2 s / 5 s fallback), the transport while the
 * Digitone leads and its status has none (protocol 6) */
static void jlpd2_pump_reads(struct jlpd2 *p, uint32_t t, int live, uint8_t *sx, size_t cap)
{
    struct jlapp *a = p->app;
    size_t n;
    int want = jlapp_mixer_wanted(a) || jlapp_masks_wanted(a);
    if (jlapp_following(a) && !jdl_proto11(&p->jdl) && t - p->read_ms >= JLAPP_FOLLOW_MS) {
        n = jdl_track_read(&p->jdl, t, sx, cap);
        p->read_ms = t;
        DG(dg->live_reads += n != 0);
        jlpd2_send(p, sx, n);
    }
    if (want && !p->mixer_was) {
        p->mixer_ms = t - JLMX_READ_MS;   /* the screen was just opened: the first read goes at once */
        p->chg_mix = 1;
    }
    p->mixer_was = (uint8_t)want;
    if (want && (p->chg_mix || t - p->mixer_ms >= jdl_mixer_fallback_ms(&p->jdl, JLMX_READ_MS))) {
        p->chg_mix = 0;
        n = jdl_mixer_read(&p->jdl, t, sx, cap);
        p->mixer_ms = t;
        DG(dg->live_mixer_reads += n != 0);
        jlpd2_send(p, sx, n);
    }
    if (live && jlapp_dn2_leads(a) && !p->jdl.st.p7_valid && t - p->tr_ms >= TR_READ_MS) {
        n = jdl_transport(&p->jdl, t, JDL_TR_READ, sx, cap);
        p->tr_ms = t;
        DG(dg->tr_sent += n != 0);
        jlpd2_send(p, sx, n);
    }
}

/* the Session page shown: every bank once when it opens, then the playing pattern's bank every 500 ms (jank_lpsess.h); closed: nothing. The scale: once a second where the
 * pads show it */
static void jlpd2_pump_session(struct jlpd2 *p, uint32_t t, uint8_t *sx, size_t cap)
{
    struct jlapp *a = p->app;
    struct jlss_req r;
    size_t n;
    for (unsigned k = 0; k < SESSION_REQS_MAX && jlapp_session_due(a, &r); k++) {
        if (r.kind == JLSS_REQ_BANK) {
            n = jdl_patterns_read(&p->jdl, t, r.bank, sx, cap);
            DG(dg->live_pat_reads += n != 0);
        } else if (r.kind == JLSS_REQ_CHAIN_READ) {
            n = jdl_chain_read(&p->jdl, t, r.bank, sx, cap);
            DG(dg->chain_sent += n != 0);
        } else {
            n = jdl_pattern(&p->jdl, t, 0, JDL_PATTERN_READ, sx, cap);
            DG(dg->live_pat_cues += n != 0);
        }
        jlpd2_send(p, sx, n);
    }
    if ((a->mode == JLAPP_MODE_NOTE || a->mode == JLAPP_MODE_STEP) && t - p->scale_ms >= SCALE_POLL_MS) {
        n = jdl_scale_read(&p->jdl, t, sx, cap);
        p->scale_ms = t;
        DG(dg->live_scale_reads += n != 0);
        jlpd2_send(p, sx, n);
    }
}

/* live control is asked for, and kept up, while there is a Digitone: with a Launchpad, and alone too (owner 2026-11-26: Jank's menu and LINK MODE need no Launchpad; alone,
 * LIVE ON asks for no note push). The Launchpad's own requests go only while it is there */
void jlpd2_pump(struct jlpd2 *p, uint32_t t)
{
    uint8_t sx[JLPD2_REQUEST_MAX];
    int live;
    if (p->dn2_up) {
        live = jlpd2_pump_live(p, t, sx, sizeof sx);
        if (p->lpx_up) {
            uint32_t tick16 = 0;
            int known = p->io.beat16(p->io.ctx, t, &tick16);
            jlapp_set_beat(p->app, known, tick16);   /* the step modes' playhead */
            jlpd2_pump_pages(p, t, live, sx, sizeof sx);
            jlpd2_pump_grid(p, t, live, sx, sizeof sx);
            jlpd2_pump_reads(p, t, live, sx, sizeof sx);
            if (live)
                jlpd2_pump_session(p, t, sx, sizeof sx);
        }
    }
    jlpd2_drain(p);
}
