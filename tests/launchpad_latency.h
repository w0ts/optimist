/* SPDX-License-Identifier: GPL-3.0-only */
/* How late a Launchpad's light follows its press on the FM-1 (included by launchpad_test.h before lpt_tests). The loop is the unit's:
 * fm1base/optimist/ui/opt_launchpad.h opt_lp_poll, every main-loop pass: the packets in (lp_in, stamped with that pass's time), lp_step, the
 * packets out. `pass` is the ms between two passes. The log is what the Launchpad would receive: a light is a Note On (CIN 9, channel 0
 * static) or a CC, number = jlx_number, colour = the last byte. */
#define LAT_LOG 4096u
#define LAT_EV 8u
static struct { uint32_t t; uint8_t num, col, ch; } lat_log[LAT_LOG];
static uint32_t lat_n, lat_t0, lat_handled[LAT_EV];   /* the log, the run's start, the time of the pass that handled each event */
struct lat_ev { uint32_t at; uint8_t cc, a, b, c; };   /* at: ms from the run's start when it reached the USB ring; cc 0: pad row a col b velocity c; 1: button CC a value b */
struct lat_res { uint32_t saw, first_ms, first_pass, final_ms, final_pass, packets, final_ok, wait; };

static void lat_drain(void)
{
    uint32_t pkt;
    while (lp_out(&pkt)) {
        uint32_t cin = pkt & 15u;
        if ((cin == 9u || cin == 0xBu) && lat_n < LAT_LOG) {
            lat_log[lat_n].t = fm1_ms - lat_t0;
            lat_log[lat_n].ch = (uint8_t)(pkt >> 8) & 15u;
            lat_log[lat_n].num = (uint8_t)(pkt >> 16);
            lat_log[lat_n].col = (uint8_t)(pkt >> 24);
            lat_n++;
        }
    }
}
static void lat_steps(uint32_t ms)               /* lpt_steps with the packets taken out as the unit's loop does (lpt_steps leaves them in the ring: the next lights wait for it to be empty) */
{
    uint32_t t;
    for (t = 0; t < ms; t += 10u) {
        fm1_ms += 10u;
        lp_step(fm1_ms);
        lat_drain();
        v14_blocks(2);
    }
    lat_n = 0;
}
static void lat_run(uint32_t pass, const struct lat_ev *e, uint32_t n, uint32_t total)
{
    uint32_t i = 0, t;
    lat_n = 0;
    lat_t0 = fm1_ms;
    for (t = 0; t <= total; t += pass) {
        fm1_ms = lat_t0 + t;
        while (i < n && e[i].at <= t) {          /* what reached the ring since the last pass is handled in this one */
            lat_handled[i] = t;
            if (e[i].cc)
                lpt_cc(e[i].a, e[i].b);
            else
                lpt_pad(e[i].a, e[i].b, e[i].c);
            i++;
        }
        lp_step(fm1_ms);
        lat_drain();
        v14_blocks(1);
    }
}
/* the light of pad (row, col) after event ev: the first packet that changes it from `pre` (a packet on another channel counts: flash, pulse), the last one,
 * and whether the last is the colour the app wants at the end. Times from the event's arrival; passes from the pass that handled it. */
static struct lat_res lat_pad(uint32_t row, uint32_t col, uint32_t pre, const struct lat_ev *e, uint32_t ev, uint32_t pass)
{
    struct lat_res r = {0, 0, 0, 0, 0, 0, 0, lat_handled[ev] - e[ev].at};
    uint8_t num = jlx_number(lp.m, row * 8u + col);
    uint32_t i, last = 0, have = 0;
    for (i = 0; i < lat_n; i++) {
        if (lat_log[i].num != num || lat_log[i].t < lat_handled[ev])
            continue;
        r.packets++;
        if (lat_log[i].ch == 0u && lat_log[i].col == pre && !have)
            continue;                            /* the refresh's resend of the colour it had */
        if (!r.saw) {
            r.saw = 1;
            r.first_ms = lat_log[i].t - e[ev].at;
            r.first_pass = (lat_log[i].t - lat_handled[ev]) / pass;
        }
        last = i, have = 1;
    }
    if (have) {
        r.final_ms = lat_log[last].t - e[ev].at;
        r.final_pass = (lat_log[last].t - lat_handled[ev]) / pass;
        r.final_ok = lat_log[last].ch == 0u && lat_log[last].col == lpt_color(row, col);
    }
    return r;
}
/* a repaint: the first packet of any light after event ev and the burst it starts (packets no more than a pass apart): its last packet, and how many it is */
static struct lat_res lat_any(const struct lat_ev *e, uint32_t ev, uint32_t pass)
{
    struct lat_res r = {0, 0, 0, 0, 0, 0, 1, lat_handled[ev] - e[ev].at};
    uint32_t i, prev = 0;
    for (i = 0; i < lat_n; i++) {
        if (lat_log[i].t < lat_handled[ev])
            continue;
        if (r.saw && lat_log[i].t - prev > pass)
            break;
        if (!r.saw) {
            r.saw = 1;
            r.first_ms = lat_log[i].t - e[ev].at;
            r.first_pass = (lat_log[i].t - lat_handled[ev]) / pass;
        }
        prev = lat_log[i].t;
        r.final_ms = lat_log[i].t - e[ev].at;
        r.final_pass = (lat_log[i].t - lat_handled[ev]) / pass;
        r.packets++;
    }
    return r;
}
static void lat_print(const char *what, uint32_t pass, struct lat_res r)   /* the table only with LAT_TABLE=1 in the environment */
{
    if (!getenv("LAT_TABLE"))
        return;
    if (r.saw)
        printf("  %-44s pass %3u: wait<=%3u first %4u ms (%2u passes) final %4u ms (%2u passes) pkts %u colour-ok %u\n", what, (unsigned)pass, (unsigned)r.wait, (unsigned)r.first_ms,
               (unsigned)r.first_pass, (unsigned)r.final_ms, (unsigned)r.final_pass, (unsigned)r.packets, (unsigned)r.final_ok);
    else
        printf("  %-44s pass %3u: wait<=%3u NO light change (packets to that pad: %u)\n", what, (unsigned)pass, (unsigned)r.wait, (unsigned)r.packets);
}
static void lat_sync(void)                       /* just after the 2 s refresh (it sends every light again: it would hide the press's own): the next one is 1.8 s or more away */
{
    uint32_t guard;
    for (guard = 0; guard < 400u && (int32_t)(lp.refresh_at - fm1_ms) < 1800; guard++)
        lat_steps(10);
    lat_steps(100);                              /* (the resend's lights have gone out) */
}
static void lat_chord_setup(void)                /* T1, a 16-step clip, step 3 a chord of keys 0, 2, 3; the step mode, settled */
{
    uint32_t k;
    uint8_t n0 = lpt_key_note(0, 0), n2 = lpt_key_note(0, 2), n3 = lpt_key_note(0, 3);
    lpt_loop_clip(16);
    trk[0].p[P_VOICE] = V_POLY;
    for (k = 0; k < NSTEP; k++)
        memset(&trk[0].step[k], 0, sizeof trk[0].step[k]), trk[0].step[k].time = ST_REST;
    trk[0].step[2] = (step_t){{n0, n2, n3}, 3, ST_NOTE, SF_ACCENT, 90, 0, 0, {0}};
    while (undo_can(0))
        undo_apply(0);
    lat_steps(1500);
    lat_sync();
}
static void lat_tests(void)
{
    static const uint32_t passes[] = {4u, 16u, 60u, 120u};
    uint32_t p;
    if (getenv("LAT_TABLE"))
        printf("launchpad press-to-light latency (host simulation; the unit's USB timing is NOT measured here)\n");
    for (p = 0; p < 4u; p++) {
        uint32_t pass = passes[p];
        {   /* an empty step pad pressed (the toggle), and a control pad never touched */
            struct lat_ev e[] = {{1, 0, 7, 5, 100}, {80, 0, 7, 5, 0}};
            uint32_t pre, ctl;
            struct lat_res r;
            lat_chord_setup();
            pre = lpt_color(7, 5), ctl = lpt_color(7, 7);
            lat_run(pass, e, 2, 1500);
            r = lat_pad(7, 5, pre, e, 0, pass);
            lat_print("step pad (empty -> on)", pass, r);
            check(r.saw && r.first_pass == 0u && r.final_ok, "launchpad latency: a step pad's press is lit in the pass that handles it (the release: its final colour)");
            r = lat_pad(7, 7, ctl, e, 0, pass);
            lat_print("control: pad (7,7) never touched", pass, r);
            check(!r.saw && r.packets == 0u, "launchpad latency: the control pad gets no packet (the harness sees the real output)");
        }
        {   /* a chord step held, a key pressed in (the key goes pink), let go */
            struct lat_ev e[] = {{1, 0, 7, 2, 100}, {500, 0, 0, 1, 100}, {560, 0, 0, 1, 0}, {1000, 0, 7, 2, 0}};
            uint32_t pre_held, pre_key;
            struct lat_res r;
            lat_chord_setup();
            pre_held = lpt_color(0, 0), pre_key = lpt_color(0, 1);
            lat_run(pass, e, 4, 1800);
            r = lat_pad(0, 0, pre_held, e, 0, pass);
            lat_print("chord: step held, its key (0,0) lights", pass, r);
            check(r.saw && r.first_pass == 0u, "launchpad latency: a held chord step lights its notes in the pass that handles the press");
            r = lat_pad(0, 1, pre_key, e, 1, pass);
            lat_print("chord: key (0,1) pressed -> pink", pass, r);
            check(r.saw && r.first_pass == 0u, "launchpad latency: a key pressed into a held chord step goes pink in the pass that handles the press");
        }
        {   /* Note mode: Mute held, a track pad pressed (dim red) */
            struct lat_ev e[] = {{1, 1, 39, 127, 0}, {300, 0, 1, 2, 100}, {360, 0, 1, 2, 0}};
            uint32_t pre;
            struct lat_res r;
            lpt_note_mode();
            lat_steps(1500);
            lat_sync();
            pre = lpt_color(1, 2);
            lat_run(pass, e, 3, 1200);
            r = lat_pad(1, 2, pre, e, 1, pass);
            lat_print("note mode: Mute held, track pad -> dim red", pass, r);
            check(r.saw && r.first_pass == 0u && r.final_ok, "launchpad latency: Mute + a track pad: dim red in the pass that handles the press");
            lpt_cc(39, 0);
            trk[2].p[P_MUTE] = 0;
            lat_steps(300);
        }
        {   /* Note mode: the right arrow: the next track, every pad repainted */
            struct lat_ev e[] = {{1, 1, 94, 127, 0}, {60, 1, 94, 0, 0}};
            uint32_t before;
            lpt_note_mode();
            lat_steps(1500);
            lat_sync();
            before = lp.app.n.track;
            lat_run(pass, e, 2, 1500);
            lat_print("note mode: right arrow: any light (first..last)", pass, lat_any(e, 0, pass));
            check(before == 0u && lp.app.n.track == 1u, "launchpad latency: the right arrow chose the next track");
            lpt_cc(93, 127), lpt_cc(93, 0);
            lat_steps(300);
        }
        {   /* the Record button (scene 8, CC 19): the FM-1's own arm, its light is read back every pass */
            struct lat_ev e[] = {{1, 1, 19, 127, 0}, {60, 1, 19, 0, 0}};
            struct lat_res r;
            lpt_note_mode();
            lat_steps(1500);
            lat_sync();
            lat_run(pass, e, 2, 1500);
            r = lat_any(e, 0, pass);
            lat_print("record button (CC 19): its light", pass, r);
            check(r.saw && r.first_pass == 0u, "launchpad latency: the Record button's light in the pass that handles the press");
            lpt_cc(19, 127), lpt_cc(19, 0);          /* (armed again: off) */
            lat_steps(300);
        }
        {   /* the mode buttons: every pad is repainted (Session 95, Note 96, Custom 97 = the step mode, Capture 98) */
            static const uint8_t ccs[] = {97, 96, 95, 98, 96};
            static const char *const names[] = {"mode: Custom (step mode) from Note: any light", "mode: Note from step: any light", "mode: Session from Note: any light", "mode: Capture from Session: any light", "mode: Note from Capture: any light"};
            uint32_t m;
            lpt_note_mode();
            lat_steps(1500);
            for (m = 0; m < 5u; m++) {
                struct lat_ev e[] = {{1, 1, 0, 127, 0}, {60, 1, 0, 0, 0}};
                struct lat_res r;
                e[0].a = e[1].a = ccs[m];
                lat_sync();
                lat_run(pass, e, 2, 1800);
                r = lat_any(e, 0, pass);
                lat_print(names[m], pass, r);
                check(r.saw && r.final_pass - r.first_pass <= (r.packets + LP_OUT - 1u) / LP_OUT - 1u,
                      "launchpad latency: a repaint (a mode change) goes out as fast as the output ring takes it: LP_OUT lights a pass, not fewer");
            }
        }
        {   /* Note mode: a key pressed (the pad's light for a played note) */
            struct lat_ev e[] = {{1, 0, 0, 3, 100}, {200, 0, 0, 3, 0}};
            uint32_t pre;
            struct lat_res r;
            lpt_note_mode();
            lat_steps(1500);
            lat_sync();
            pre = lpt_color(0, 3);
            lat_run(pass, e, 2, 1200);
            r = lat_pad(0, 3, pre, e, 0, pass);
            lat_print("note mode: key (0,3) pressed", pass, r);
            check(r.saw && r.first_pass == 0u, "launchpad latency: a key pressed in Note mode is lit in the pass that handles the press");
        }
    }
}
