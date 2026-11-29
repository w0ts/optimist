/* SPDX-License-Identifier: GPL-3.0-only */
/* tests/editor_sync_test.c with FELUCCA_LAUNCHPAD=1: a Launchpad X on the USB host plays and edits the FM-1 (firmware/src/io/launchpad/:
 * jank's app, third_party/jank, with the FM-1 as its unit, lp_unit.c). The test is the Launchpad: it takes the packets the app sends
 * (lp_out) and gives it what a Launchpad X sends (lp_in): Programmer mode's answer, pad presses. Included after editor_v14.h (its
 * v14_blocks: the audio interrupt's events and render). */
static uint8_t lpt_sel_calls;
static void track_select(uint32_t i) { song.sel = (uint8_t)i; lpt_sel_calls++; }   /* (op_input.c's: what it does to the model) */
static char lpt_said[32];
static void ui_lpmsg(const char *m) { str_cpy(lpt_said, m, sizeof lpt_said); }   /* (the UI's full-screen Launchpad message: ui/optimist/op_state.c) */
#include "../firmware/src/io/launchpad/launchpad.c"

static uint32_t lpt_sysex, lpt_lights, lpt_other;  /* what the app sent since lpt_take's last reset */
static uint8_t lpt_first[12];                       /* the first SysEx's first bytes */
static void lpt_take(void)                         /* the Launchpad reads what the app sent */
{
    uint32_t p, k = 0;
    lpt_sysex = lpt_lights = lpt_other = 0;
    while (lp_out(&p)) {
        uint32_t cin = p & 15u;
        if (cin >= 4u && cin <= 7u) {
            if (lpt_sysex < 4u)
                for (uint32_t j = 1; j < 4u && k < sizeof lpt_first; j++)
                    lpt_first[k++] = (uint8_t)(p >> (8u * j));
            lpt_sysex++;
        } else if (cin == 9u || cin == 0xBu) {
            lpt_lights++;
        } else {
            lpt_other++;
        }
    }
}
static void lpt_steps(uint32_t ms)                 /* the main loop for ms: the app's step every 10 ms, the audio blocks between */
{
    for (uint32_t t = 0; t < ms; t += 10u) {
        fm1_ms += 10u;
        lp_step(fm1_ms);
        v14_blocks(2);
    }
}
static void lpt_pad(uint32_t row, uint32_t col, uint32_t vel)   /* a pad (row 0 the bottom) as the X sends it in Programmer mode */
{
    uint32_t note = 10u * (row + 1u) + col + 1u;
    lp_in(0x19u | (vel ? 0x90u : 0x80u) << 8 | note << 16 | vel << 24);   /* (cable 1, CIN 9 / 8) */
}

static void lpt_cc(uint32_t cc, uint32_t val)      /* a top button (CC 91..98: up down left right Session Note Custom Capture) or a scene button (CC 19 = scene 8, the bottom one) */
{
    lp_in(0x1Bu | 0xB0u << 8 | cc << 16 | val << 24);   /* (cable 1, CIN B) */
}

static void lpt_tests(void)
{
    uint32_t i;
    for (i = 0; i < NPART; i++) {
        host_preset(&trk[i], 0, 1);
        trk[i].p[P_VOICE] = V_POLY;
        trk[i].p[P_MUTE] = 0;
        memset(trk[i].step, 0, sizeof trk[i].step);
        trk[i].p[P_SLEN] = 16, trk[i].p[P_SDIV] = DUR_DEF_16, trk[i].p[P_SGATE] = 64;
    }
    memset(trk[TRK_DRUM].dstep, 0, sizeof trk[TRK_DRUM].dstep);
    trk[TRK_DRUM].p[P_SLEN] = 16, trk[TRK_DRUM].p[P_SDIV] = DUR_DEF_16;
    song.g[G_BPM] = 120;
    song.solo = 0;
    song.sel = 0;
    transport_req = 2;
    v14_blocks(4);
    v14_stable();
    usb.config = 1;
    fm1_ms += 10000;

    check(lp_name_ok("Launchpad X") && !lp_name_ok("Launchpad Mini MK3") && !lp_name_ok("Launchkey Mini MK3") && !lp_name_ok("") && !lp_name_ok(NULL),
          "launchpad: a Launchpad X is one (the X only on the FM-1: jank_fm1.h JLX_ONLY_X); a Mini MK3, a Launchkey, no name: not");

    /* attach: Programmer mode after the wait, the setup after its answer, the lights after the settle */
    lp_attach("Launchpad X");
    lpt_steps(100);
    lpt_take();
    check(lpt_sysex == 0u && lpt_lights == 0u, "launchpad: nothing sent in its first 500 ms (it settles after plugging in)");
    lpt_steps(500);
    lpt_take();
    check(lpt_sysex == 3u && lpt_first[0] == 0xF0 && lpt_first[1] == 0x00 && lpt_first[2] == 0x20 && lpt_first[3] == 0x29 && lpt_first[5] == 0x0C &&
          lpt_first[6] == 0x0E && lpt_first[7] == 0x01 && lpt_lights == 0u,
          "launchpad: Programmer mode (F0 00 20 29 02 0C 0E 01 F7: three SysEx packets), no light before it answers");
    lp_in(0x04u | 0xF0u << 8 | 0x00u << 16 | 0x20u << 24);   /* its answer: F0 00 20 29 02 0C 0E 01 F7 */
    lp_in(0x04u | 0x29u << 8 | 0x02u << 16 | 0x0Cu << 24);
    lp_in(0x07u | 0x0Eu << 8 | 0x01u << 16 | 0xF7u << 24);
    lpt_steps(20);
    lpt_take();
    check(lpt_sysex >= 1u && lpt_lights == 0u, "launchpad: its answer: the setup SysEx, still no light (the settle)");
    lpt_steps(600);
    lpt_take();
    check(lpt_lights >= 16u, "launchpad: after the settle, the lights (Note mode: the pads in the scale's colours)");

    /* a pad plays the selected track (Note mode, the app's track 0 = T1), its release ends the note */
    lpt_pad(0, 0, 100);
    v14_blocks(2);
    check(lu.nheld == 1u && lu.held[0].trk == 0u && v14_gates() >= 1u, "launchpad: a pad down: a note on T1, held, sounding");
    lpt_pad(0, 0, 0);
    v14_blocks(40);
    check(lu.nheld == 0u && v14_gates() == 0u, "launchpad: the pad up: the note ends");

    /* a lane track: a pad is that lane's hit whatever its pitch */
    lp.app.n.track = LU_LANE0 + 2u;
    lpt_pad(1, 5, 90);   /* (outside the 4x4 of the drum quadrant, which Note mode shows on the drum track) */
    check(lu.nheld == 1u && lu.held[0].trk == TRK_DRUM && lu.held[0].note == 2u, "launchpad: on jank track 6 (lane 2) a pad hits the drum track's lane 2");
    lpt_pad(1, 5, 0);
    lp.app.n.track = TRK_DRUM;                       /* the drum track as a whole: a note plays the lane whose instrument it is */
    lp_act(&(struct jlapp_act){JLAPP_ACT_NOTE_ON, TRK_DRUM, (uint8_t)LANE_NOTE_OF(1), 100, 0, 0, 0});
    check(lu.nheld == 1u && lu.held[0].note == 1u, "launchpad: on jank track 3 a note hits the lane of its instrument (lane 1's note)");
    lp_act(&(struct jlapp_act){JLAPP_ACT_NOTE_OFF, TRK_DRUM, (uint8_t)LANE_NOTE_OF(1), 0, 0, 0, 0});
    lp.app.n.track = 0;

    /* the lights follow what the FM-1 plays: a step of T2 played comes back as a pushed note */
    trk[1].step[2] = (step_t){{64}, 1, ST_NOTE, 0, 90, 0, 0, {0}};
    transport_req = 1;
    for (i = 0; i < 2u * FS / CTL && !lp.app.recent[0].used; i++) {
        v14_blocks(1);
        if (!(i & 15u)) {
            fm1_ms += 16u * CTL * 1000u / FS;
            lp_step(fm1_ms);
        }
    }
    {
        int seen = 0;
        for (i = 0; i < JLAPP_RECENT; i++)
            seen |= lp.app.recent[i].used && lp.app.recent[i].track == 1u && lp.app.recent[i].note == 64u;
        check(seen && lp.app.transport, "launchpad: T2's step played (note 64) reaches the app's lights; the transport's light is on");
    }
    transport_req = 2;
    v14_blocks(4);
    memset(&trk[1].step[2], 0, sizeof trk[1].step[2]);

    /* the mixer's acts: a lane's pan and VOL, the mutes over the 4 tracks and the lanes */
    lp_act(&(struct jlapp_act){JLAPP_ACT_MIX, LU_LANE0 + 1u, 0, 100, 0, JDL_MIX_PAN, 0});
    check(dlm_pan[1] == 36, "launchpad: a lane track's PAN fader: the lane's pan (100 is +36)");
#if FELUCCA_DRUM_EDIT
    lp_act(&(struct jlapp_act){JLAPP_ACT_MIX, LU_LANE0 + 1u, 0, 127, 0, JDL_MIX_VOL, 0});
    check(dl.ofs[1][DE_LEVEL] == LU_DB_MAX && lu_mix_get(LU_LANE0 + 1u, JDL_MIX_VOL) == 127u, "launchpad: a lane track's VOL: its LEVEL edit (127 is +6 dB)");
    dl.ofs[1][DE_LEVEL] = 0;
#endif
    lp_act(&(struct jlapp_act){JLAPP_ACT_MUTE, 0, (uint8_t)(1u << 1 | 1u << (LU_LANE0 + 3u)), 0, 0, 0, 0});
    check(trk[1].p[P_MUTE] && !trk[0].p[P_MUTE] && dlm_muted(3) && !dlm_muted(2), "launchpad: MUTE's mask: T2 and lane 3 muted, the rest not");
    lp_act(&(struct jlapp_act){JLAPP_ACT_MUTE, 0, 0, 0, 0, 0, 0});
    dlm_pan[1] = 0;

    /* the loop selector v2 (jank's step modes, 2026-11-29): the FM-1 loops a range of STEPS for each track (seq.c trk_loop) and can lengthen a clip up to NSTEP, the pads show it back */
    check(lp.app.loop_ok && lp.app.loop_per_track && lp.app.loop_extend && lp.app.loop_max == NSTEP && NSTEP == 64, "launchpad: the FM-1 loops steps, a loop for each track, and lengthens a clip up to 64 steps");
    for (i = 0; i < NPART; i++)
        trk[i].p[P_SLEN] = 64;
    {
        struct jdl_page pg;
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 16, 32, 0, 1, 0});         /* T1: steps 16..47, its own (op 1) */
        check(trk[0].lp_start == 16u && trk[0].lp_len == 32u && trk[1].lp_len == 0u, "launchpad: a LOOP act (steps 16..47, op 1) loops that track only");
        check(lu_page(0, 1, &pg) && pg.loop_start == 16u && pg.loop_len == 32u && pg.pages == 4u, "launchpad: its STEPS page reports the loop in steps (16, 32)");
        check(lu_page(1, 0, &pg) && pg.loop_len == 0u && pg.loop_start == 0u, "launchpad: another track reports no loop");
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 8, 8, 0, 1, 0});           /* one block of 8, on any step */
        check(trk[0].lp_start == 8u && trk[0].lp_len == 8u, "launchpad: a loop of one block (8 steps from step 8)");
        trk[TRK_DRUM].p[P_SLEN] = 64;
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, LU_LANE0 + 1u, 48, 16, 0, 1, 0});   /* a lane track: the drum track's loop */
        check(trk[TRK_DRUM].lp_start == 48u && trk[TRK_DRUM].lp_len == 16u && lu_page(LU_LANE0 + 1u, 3, &pg) && pg.loop_start == 48u && pg.loop_len == 16u,
              "launchpad: a lane's loop is the drum track's (steps 48..63), and its pages say so");
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 0, 0, 0, 1, 0});
        check(trk[0].lp_len == 0u && trk[TRK_DRUM].lp_len == 16u, "launchpad: a LOOP act with length 0 puts the track back to the whole pattern");
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 8, 24, 0, 0, 0});          /* op 0: the whole pattern's: every track */
        check(trk[0].lp_start == 8u && trk[1].lp_start == 8u && trk[2].lp_len == 24u && trk[3].lp_len == 24u,
              "launchpad: a LOOP act for the whole pattern (op 0) loops every track");
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 0, 64, 0, 1, 0});          /* all of the pattern: no loop */
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 100, 8, 0, 1, 0});         /* past the pattern: nothing changes */
        check(trk[0].lp_len == 0u && trk[1].lp_len == 24u, "launchpad: all the pattern's steps clear the loop; a start past the length changes nothing");
        for (i = 0; i < NTRK; i++)
            trk[i].lp_len = 0;
        /* the extension: LEN first, the new steps empty, then the loop */
        trk[0].p[P_SLEN] = 16;
        for (i = 0; i < NSTEP; i++)
            trk[0].step[i].n = 1, trk[0].step[i].time = ST_NOTE;
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 16, 16, 0, 1, 32});        /* steps 16..31 of a clip that becomes 32 */
        check(trk[0].p[P_SLEN] == 32 && trk[0].lp_start == 16u && trk[0].lp_len == 16u, "launchpad: a LOOP act with len 32 lengthens the track to 32 steps, then loops 16..31");
        check(trk[0].step[15].n == 1u && trk[0].step[16].n == 0u && trk[0].step[31].n == 0u && trk[0].step[32].n == 1u, "launchpad: the new steps (16..31) are empty, the others as they were");
        check(lu_page(0, 1, &pg) && pg.pages == 2u && pg.length == 32u && pg.loop_start == 16u, "launchpad: its STEPS page now has 2 pages of a 32-step clip");
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 0, 0, 0, 1, 64});          /* the longest the FM-1 has: 64, no loop */
        check(trk[0].p[P_SLEN] == 64 && trk[0].lp_len == 0u, "launchpad: LEN 64 (the longest), no loop");
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 0, 0, 0, 1, 72});          /* past NSTEP: refused */
        check(trk[0].p[P_SLEN] == 64, "launchpad: a length past the FM-1's 64 steps changes nothing");
        trk[1].p[P_SLEN] = 16;
        lp_act(&(struct jlapp_act){JLAPP_ACT_LOOP, 0, 0, 0, 0, 0, 24});          /* op 0: every track whose clip is shorter than 24 */
        check(trk[1].p[P_SLEN] == 24 && trk[0].p[P_SLEN] == 64, "launchpad: the whole pattern's extension (op 0) lengthens the shorter tracks and leaves the longer");
        for (i = 0; i < NTRK; i++)
            trk[i].lp_len = 0;
    }
    for (i = 0; i < NPART; i++)
        trk[i].p[P_SLEN] = 16;
    trk[TRK_DRUM].p[P_SLEN] = 16;

    /* the parts and lanes layout (the User 2026-11-29): the drum step mode's quadrant is the parts (top row) and the lanes (the kick bottom left); Note mode has 4 tracks; the Record button */
    {
        struct jlx_frame f;
        uint32_t k;
        check(lp.app.lanes == 1 && JLN_LANES == DRUM_LANES && JLN_LANE0 == LU_LANE0, "launchpad: the parts and lanes layout is on");
        lp.app.n.track = 0;
        lpt_cc(97, 127);                             /* Custom: melodic step, again: drum step */
        lpt_cc(97, 0);
        lpt_cc(97, 127);
        lpt_cc(97, 0);
        check(lp.app.mode == JLAPP_MODE_STEP && lp.app.step_kind == JLST_DRUM, "launchpad: Custom twice is the drum step mode");
        lpt_steps(30);
        lpt_pad(3, 1, 100);                          /* P2 (the quadrant's top row, 2nd pad) */
        lpt_pad(3, 1, 0);
        check(lp.app.n.track == 1u && song.sel == 1u && lu.nheld == 0u, "launchpad: a part pad selects that part (the FM-1's T2) and plays nothing");
        for (k = 0; k < DRUM_LANES; k++) {           /* lane k: x k % 4, y k / 4 (the kick bottom left) */
            lpt_pad(k / 4u, k % 4u, 100);
            v14_blocks(2);
            check(lp.app.n.track == LU_LANE0 + k && song.sel == TRK_DRUM && lu.nheld == 1u && lu.held[0].trk == TRK_DRUM && lu.held[0].note == k,
                  "launchpad: a lane pad selects that lane and hits it (the kick bottom left, then left to right and upward)");
            lpt_pad(k / 4u, k % 4u, 0);
            v14_blocks(40);
            check(lu.nheld == 0u, "launchpad: the lane pad up: the hit's note ends");
        }
        lpt_pad(2, 2, 100);                          /* the two spare pads of the third lane row */
        lpt_pad(3, 3, 100);
        check(lp.app.n.track == LU_LANE0 + DRUM_LANES - 1u && lu.nheld == 0u, "launchpad: a spare pad does nothing");
        lpt_cc(93, 127);                             /* left: Note's track arrows: from a lane they step from the drum track */
        lpt_cc(93, 0);
        check(lp.app.n.track == 2u && song.sel == 2u, "launchpad: left from a lane: the part before the drum track");
        lpt_cc(94, 127);
        lpt_cc(94, 0);
        lpt_cc(94, 127);                             /* right twice: the drum track, then no further */
        lpt_cc(94, 0);
        check(lp.app.n.track == TRK_DRUM && song.sel == TRK_DRUM, "launchpad: right stops at the drum track (4 tracks)");

        /* the Record button (scene 8): the FM-1's own REC arm; its light is the FM-1's state */
        lpt_cc(96, 127);                             /* a tap on Note: back to Note mode */
        lpt_cc(96, 0);
        /* Note mode on the drum track (the User 2026-11-29): the lower-left 4x4 is the drum step mode's quadrant: a lane pad hits the lane without selecting it, a part pad selects the part, a spare pad nothing */
        check(lp.app.mode == JLAPP_MODE_NOTE && lp.app.n.track == TRK_DRUM, "launchpad: Note mode on the drum track");
        jlapp_frame(&lp.app, &f);
        check(f.led[JLX_PAD0 + 3u * 8u].color == JLST_COLOR_PART_DIM && f.led[JLX_PAD0].color == JLST_COLOR_TRACK_IDLE && f.led[JLX_PAD0 + 2u * 8u + 2u].color == 0,
              "launchpad: Note mode's lower-left 4x4 on the drum track: the parts light blue on its top row, the lanes yellow, the spare pads dark");
        lpt_pad(1, 2, 100);                          /* lane 7 (x 2, y 1) */
        v14_blocks(2);
        check(lp.app.n.track == TRK_DRUM && song.sel == TRK_DRUM && lu.nheld == 1u && lu.held[0].trk == TRK_DRUM && lu.held[0].note == 6u, "launchpad: Note mode: a lane pad hits the lane (not selected)");
        lpt_pad(1, 2, 0);
        v14_blocks(40);
        check(lu.nheld == 0u, "launchpad: Note mode: the lane pad up: the hit ends");
        lpt_pad(2, 3, 100);                          /* a spare pad */
        lpt_pad(2, 3, 0);
        check(lu.nheld == 0u && lp.app.n.track == TRK_DRUM, "launchpad: Note mode: a spare pad of the 4x4 does nothing");
        lpt_pad(3, 0, 100);                          /* P1 */
        lpt_pad(3, 0, 0);
        check(lp.app.n.track == 0u && song.sel == 0u && lu.nheld == 0u, "launchpad: Note mode: a part pad selects the part, no sound");
        lpt_cc(94, 127);                             /* right: P2, P3, the drum track again */
        lpt_cc(94, 0);
        lpt_cc(94, 127);
        lpt_cc(94, 0);
        lpt_cc(94, 127);
        lpt_cc(94, 0);
        check(lp.app.n.track == TRK_DRUM, "launchpad: Note mode: the arrows are back on the drum track");
        transport_req = 2;
        v14_blocks(4);
        song.rec = 0;
        rec_wait = 0;
        lpt_steps(1100);
        jlapp_frame(&lp.app, &f);
        check(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED_THIRD, "launchpad: Record is dim red while nothing is armed");
        lpt_cc(19, 127);                             /* scene 8 */
        lpt_cc(19, 0);
        check(rec_wait == 1u && song.rec == 0u && !strcmp(lpt_said, "RECORD ON"), "launchpad: Record stopped: armed (rec_wait), as the REC key does");
        lpt_steps(20);
        jlapp_frame(&lp.app, &f);
        check(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED, "launchpad: Record is lit RED when armed");
        lpt_steps(1100);
        jlapp_frame(&lp.app, &f);
        check(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED && rec_wait == 1u, "launchpad: the light follows the FM-1's own state (armed): still RED after the hold");
        lpt_cc(19, 127);
        lpt_cc(19, 0);
        check(rec_wait == 0u && song.rec == 0u, "launchpad: Record again: disarmed");
        lpt_steps(1100);
        jlapp_frame(&lp.app, &f);
        check(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED_THIRD, "launchpad: dim red again");
        rec_wait = 1;                                /* armed by the panel's REC key: the light follows */
        lpt_steps(30);
        jlapp_frame(&lp.app, &f);
        check(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED, "launchpad: armed from the panel: the button is lit");
        rec_wait = 0;
        song.rec = 1u << TRK_DRUM;                   /* recording */
        lpt_steps(30);
        jlapp_frame(&lp.app, &f);
        check(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED, "launchpad: recording: the button is lit");
        lpt_cc(19, 127);                             /* a press while recording: off */
        lpt_cc(19, 0);
        check(song.rec == 0u && rec_wait == 0u, "launchpad: Record while recording: the take ends");
        lpt_steps(1100);

        /* the drum pads record a hit: armed and stopped, the first lane pad starts the take and its hit lands on step 1 (the way a MIDI key's does) */
        lpt_cc(97, 127);
        lpt_cc(97, 0);
        check(lp.app.mode == JLAPP_MODE_STEP, "launchpad: Custom: a step mode again");
        memset(trk[TRK_DRUM].dstep, 0, sizeof trk[TRK_DRUM].dstep);
        lpt_cc(19, 127);
        lpt_cc(19, 0);
        check(rec_wait == 1u, "launchpad: armed in a step mode (the same button on every page)");
        lpt_pad(0, 0, 100);                          /* lane 1 (the kick): the hit starts the transport and is recorded */
        for (k = 0; k < 20u && !song.playing; k++)
            v14_blocks(2);
        v14_blocks(8);
        lpt_pad(0, 0, 0);
        v14_blocks(40);
        check(song.playing && song.rec == (1u << TRK_DRUM) && rec_wait == 0u && dstep_mask(&trk[TRK_DRUM].dstep[0]) & 1u, "launchpad: Record armed, a lane pad: the take starts and the hit is recorded on step 1");
        lpt_steps(30);
        jlapp_frame(&lp.app, &f);
        check(f.led[JLX_SIDE0 + JLAPP_SIDE_RECORD].color == JLAPP_RED, "launchpad: recording: lit");
        lpt_pad(1, 1, 100);                          /* running and recording: a lane pad plays (to be recorded) */
        v14_blocks(2);
        check(lu.nheld == 1u && lu.held[0].note == 5u, "launchpad: while recording the lane pads play with the transport running");
        lpt_pad(1, 1, 0);
        v14_blocks(40);
        lpt_cc(19, 127);
        lpt_cc(19, 0);
        check(song.rec == 0u, "launchpad: off");
        lpt_pad(1, 1, 100);                          /* running, not recording: a lane pad only selects (as the drum pads do) */
        v14_blocks(2);
        check(lu.nheld == 0u, "launchpad: running and not recording the lane pads do not play");
        lpt_pad(1, 1, 0);
        transport_req = 2;
        v14_blocks(4);
        memset(trk[TRK_DRUM].dstep, 0, sizeof trk[TRK_DRUM].dstep);
        song.rec = 0;
        rec_wait = 0;
        lpt_cc(96, 127);
        lpt_cc(96, 0);
        lp.app.n.track = 0;
        song.sel = 0;
        lpt_steps(1100);
    }

    /* detach: what the pads held ends, nothing more goes out */
    lpt_pad(2, 2, 100);
    lp_detach();
    v14_blocks(40);
    lpt_steps(50);
    lpt_take();
    check(lu.nheld == 0u && v14_gates() == 0u && lpt_sysex + lpt_lights == 0u && !lv_tap_q.on,
          "launchpad: unplugged: its notes end, the tap stops, nothing is sent");
}
