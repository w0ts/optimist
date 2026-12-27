/* SPDX-License-Identifier: GPL-3.0-only */
/* USB audio capture routing (FELUCCA_USB_AUDIO): where each source of the mix goes among the four capture channels
 * (SYSTEM > USB AUDIO, one line a source; the user, 2026-10-17: "each track, including master, can be assigned to none, 1,
 * 2, 1+2, 3, 4, 3+4", and the drum lanes), and the taps in the mix that only a source's choice turns on. Included by core.h
 * (the drums and fx.c write the taps); usb_audio_route.c builds the channels from them (audio.c ua_block).
 *
 * The sources, and where each is taken:
 *   MASTER       the master bus in stereo at a fixed level, whatever the volume knob says (the user, 2026-10-29: "the main
 *                volume knob should NOT control the volume of the USB audio", "USB audio out has no volume control"; "same
 *                limiter as the output"): the bus after the returns, PUNCH and the master inserts (the master's DYN: its
 *                compressor), through an output stage of its own as the FM-1's output would be at full volume
 *                (MASTER_VOL at 4096, the knob at its top; the DC blocker; the limiter and the knee, or LIMIT's brickwall
 *                with its CEIL and lookahead), never the knob's level. Not the menu's LOWCUT / BASS+ (the small
 *                speaker's). fx.c ua_mst_out, from mix_finish, only while MASTER is routed and the host records.
 *   T1 T2 T3     a synth track's stem: after its inserts, its LEVEL and its mute, before its pan, its sends, the FX buses
 *                and the master (POST-fader: what the track contributes to the mix, without the space). Mono.
 *   DRUMS        the drum track's stem: its lanes summed (mono), each after its lane level, cut and inserts and the drum
 *                track's level and mute, before the lanes' and the track's pan and the drum bus inserts.
 *   DRUM BUS     the drum bus in stereo: after its pans and its two insert slots (dbus_run), before its sends and the master.
 *   DR1..DR10    one drum lane's own share of DRUMS (the same point: post lane level / cut / inserts and the track's level
 *                and mute, pre pan). Only the lanes routed are tapped, only while the host records: a voice of another
 *                lane costs one mask test a block (drums.c, drum_x0x.c, fx.c dins_post). The declick tail of a stopped
 *                voice (drums.tail) belongs to no lane: it is in DRUMS only.
 *   RET A B C    an FX return in stereo, as the mixer's MASTER page lists them (fx_slots.c fxs_card: return k's send line,
 *                whatever it holds: the chorus, the delay, the reverb, or another type): its wet after the return's own
 *                processing, its return level and MUTE, as it enters the master (before PUNCH, the master inserts and the
 *                volume): what the return adds to the mix. A return with nothing in it (or none on its line) records
 *                silence. Named by the slot, not by its type: the choice belongs to the return, whatever type it holds
 *                later (the mixer's "A SENDS" .. "C SENDS"). Only the returns routed are tapped, only while the host records
 *                (ua_ret_block): none routed, a test a line a block (fx.c fx_buses, rt_line).
 * The destinations: NONE, 1, 2, 1+2, 3, 4, 3+4. A stereo source (MASTER, DRUM BUS, RET A B C) on a pair goes left to the first channel,
 * right to the second; on one channel, its two sides to mono, (L + R) / 2 (each side x 0.5, -6.02 dB: never clips; a
 * floor). A mono source on a pair is on both. Sources on one channel add up (the capture clips at its conversion,
 * usb_audio_stream.c ua_clip). PRE-fader stems are not offered: a stem is the track's contribution at its mixer level (a
 * muted track records silence). Defaults = the routing before this setting: T1 on 1, T2 on 2, T3 on 3, DRUMS on 4. */
enum { UAS_MAIN, UAS_T1, UAS_T2, UAS_T3, UAS_DRUMS, UAS_DBUS, UAS_DR1, UAS_RA = UAS_DR1 + DRUM_LANES, UAS_N = UAS_RA + 3 };
/* (stored in this order: settings record "UAR3", a byte a source, the record's unused bytes 0 = NONE: RET A B C came
 * after the lanes 2026-10-29, so a record of before reads them NONE; SYSTEM > USB AUDIO shows them so, their own row) */
#ifndef FELUCCA_USB_AUDIO_8
#define FELUCCA_USB_AUDIO_8 0                   /* 1: eight capture channels (the builder's USB_AUDIO_8; ua_mx.h) */
#endif
#if FELUCCA_USB_AUDIO_8
enum { UAD_NONE, UAD_1, UAD_2, UAD_12, UAD_3, UAD_4, UAD_34, UAD_5, UAD_6, UAD_56, UAD_7, UAD_8, UAD_78, UAD_N };   /* (the
                                                 * first seven as with four channels: a stored setting reads the same) */
#define UA_ROUTE_N 8u
static const uint8_t UAD_MASK[UAD_N] = {0u, 1u, 2u, 3u, 4u, 8u, 12u, 16u, 32u, 48u, 64u, 128u, 192u};
static uint8_t ua_dst[UAS_N] = {[UAS_T1] = UAD_12, [UAS_T2] = UAD_34, [UAS_T3] = UAD_56, [UAS_DBUS] = UAD_78};   /* the setting */
#else
enum { UAD_NONE, UAD_1, UAD_2, UAD_12, UAD_3, UAD_4, UAD_34, UAD_N };   /* a source's channels */
#define UA_ROUTE_N 4u                           /* the capture channels (usb_audio_stream.c UA_CAP_CHANNELS) */
static const uint8_t UAD_MASK[UAD_N] = {0u, 1u, 2u, 3u, 4u, 8u, 12u};   /* each destination's channels, a bit each */
static uint8_t ua_dst[UAS_N] = {[UAS_T1] = UAD_1, [UAS_T2] = UAD_2, [UAS_T3] = UAD_3, [UAS_DRUMS] = UAD_4};   /* the setting */
static uint8_t ua_ident = 1;                    /* ua_dst is the default: the stems go out as they are (no routing) */
#endif
static uint8_t ua_dbus_on;                      /* the drum bus is routed */
#if !FELUCCA_USB_AUDIO_8
static uint8_t ua_lane_ch;                      /* the channels some lane goes to */
#endif
static uint16_t dlt_mask;                       /* the lanes routed (main loop: ua_route_apply) */
#if !FELUCCA_USB_AUDIO_8
static uint8_t dlt_chm[DRUM_LANES];             /* each lane's channels, a bit each (UAD_MASK) */
#endif
#ifndef FELUCCA_USB_AUDIO_PC
#define FELUCCA_USB_AUDIO_PC 0                  /* (the builder's USB_AUDIO_PC) */
#endif
#if FELUCCA_USB_AUDIO_PC
/* the computer's routing (editor command 113, io/editor/ed_uamx.c), in the setting's place for as long as it keeps asking:
 * a lease. Never stored; when it ends or is let go, the user's setting (ua_dst) is back */
static uint8_t ua_host_m[UAS_N];                /* each source's channels, a bit each: any set, not only UAD_MASK's */
static uint8_t ua_host_on;                      /* the computer holds the routing */
static uint32_t ua_host_t0, ua_host_ms;         /* its lease: since, for */
static uint32_t ua_clips[UA_ROUTE_N];           /* .. each channel's clipped samples while it holds it, since power-on */
#define UA_HOST_ON ua_host_on
/* every channel's level while the computer holds the routing: UA_PAD_DB lower where the capture is 24 bits (fm1-base's
 * opt_core.c: UA_CAP_24, usb_audio_route.c ua_cap24), told by GET so that the program can add it back; UA_CAP_FULL: the
 * value that clips then. Eight channels: 16 bits each, the lowered value's two lowest bits are lost there */
#if defined(UA_CAP_24) || FELUCCA_USB_AUDIO_8
#define UA_PAD_DB 12u                           /* (two bits: 12.04 dB) */
#define UA_CAP_FULL 131072u
#else
#define UA_PAD_DB 0u
#define UA_CAP_FULL 32768u
#endif
#define UA_MASK(s) (ua_host_on ? ua_host_m[s] : UAD_MASK[ua_dst[s] % UAD_N])
#else
#define UA_HOST_ON 0
#define UA_MASK(s) UAD_MASK[ua_dst[s] % UAD_N]
#endif
/* this block's (fx.c capture_clear, at the block's start): the taps above while the host takes the capture, else 0 */
static uint16_t dlt_live;
static uint8_t ua_dbus_live;
#if !FELUCCA_USB_AUDIO_8
static int32_t dlt_buf[UA_ROUTE_N][CTL];        /* the routed lanes, summed per channel, this block */
#endif
static int32_t ua_dbus[2][CTL];                 /* the drum bus, this block (dbus_run) */
static uint8_t ua_ret_on;                       /* the returns routed: bit k = RET A B C (main loop: ua_route_apply) */
static uint8_t ua_ret_live;                     /* this block: the send lines tapped, bit j = line j (CHO DLY REV) */
static uint8_t ua_ret_ln[3] = {0xFF, 0xFF, 0xFF};   /* this block: RET A B C's line (0xFF: none, or not tapped) */
static int32_t ua_ret[3][2][CTL] __attribute__((section(".pool")));   /* a line's wet L R, this block (the pool: main RAM is full) */
static uint8_t ua_mst_on;                       /* MASTER is routed (main loop: ua_route_apply) */
static uint8_t ua_mst_live;                     /* this block: the master bus tapped (dlt_block) */
static int32_t ua_mst[2u * CTL] __attribute__((section(".pool")));   /* MASTER this block, L R interleaved (fx.c ua_mst_out) */

/* the returns' taps of the block (fx.c capture_clear, after dlt_block): on, the host takes the capture; ln, return k's
 * line (fx_slots.c fxs_line + 1: slot k + 1's), lnl the lines with a return (fxs_lnl). Each routed return with a line:
 * its line tapped, cleared for the stages to add into */
AINL void ua_ret_block(uint32_t on, const uint8_t *ln, uint32_t lnl, uint32_t n)
{
    uint32_t k, j, i, live = 0;
    if (!on || !ua_ret_on) {                            /* (none routed, or not taken: no tap, nothing to look at) */
        ua_ret_live = 0;
        ua_ret_ln[0] = ua_ret_ln[1] = ua_ret_ln[2] = 0xFF;
        return;
    }
    for (k = 0; k < 3u; k++) {
        j = ln[k];
        ua_ret_ln[k] = 0xFF;
        if ((ua_ret_on >> k & 1u) && j < 3u && (lnl >> j & 1u)) {
            ua_ret_ln[k] = (uint8_t)j, live |= 1u << j;
            for (i = 0; i < n; i++)
                ua_ret[j][0][i] = ua_ret[j][1][i] = 0;
        }
    }
    ua_ret_live = (uint8_t)live;
}

#if !FELUCCA_USB_AUDIO_8
/* lane ln's samples i0..i1 of b (its voice's, drum_sends.c dsend_buf) added to its channels, when it is routed */
AINL void dlt_add(uint32_t ln, const int32_t *b, uint32_t i0, uint32_t i1)
{
    if (ln < DRUM_LANES && ((dlt_live >> ln) & 1u)) {
        uint32_t m = dlt_chm[ln], c, i;
        for (c = 0; m; c++, m >>= 1)
            if (m & 1u) {
                int32_t *t = dlt_buf[c & (UA_ROUTE_N - 1u)];
                for (i = i0; i < i1; i++)
                    t[i] += b[i];
            }
    }
}
/* the block's taps on (fx.c capture_clear): cleared for the block to add into */
AINL void dlt_block(uint32_t on, uint32_t n)
{
    uint32_t i, s;
    dlt_live = on ? dlt_mask : 0u;
    ua_dbus_live = (uint8_t)(on && ua_dbus_on);
    ua_mst_live = (uint8_t)(on && ua_mst_on);
    if (dlt_live)
        for (s = 0; s < UA_ROUTE_N; s++)
            for (i = 0; i < n; i++)
                dlt_buf[s][i] = 0;
}
#endif
/* the drum bus after its inserts (fx.c dbus_run's end; the drums alone on mix_l / mix_r then) */
AINL void ua_dbus_tap(const int32_t *l, const int32_t *r, uint32_t n)
{
    uint32_t i;
    if (!ua_dbus_live)
        return;
    for (i = 0; i < n; i++) {
        ua_dbus[0][i] = l[i];
        ua_dbus[1][i] = r[i];
    }
}
/* the factory setting of source s: the tracks and the drums on a channel each; with eight, in stereo on a pair each */
static uint8_t ua_dst_def(uint32_t s)
{
#if FELUCCA_USB_AUDIO_8
    return s == UAS_T1 ? UAD_12 : s == UAS_T2 ? UAD_34 : s == UAS_T3 ? UAD_56 : s == UAS_DBUS ? UAD_78 : UAD_NONE;
#else
    return s == UAS_T1 ? UAD_1 : s == UAS_T2 ? UAD_2 : s == UAS_T3 ? UAD_3 : s == UAS_DRUMS ? UAD_4 : UAD_NONE;
#endif
}
#if FELUCCA_USB_AUDIO_8
#include "ua_mx.h"                              /* (its own taps, ua_route_apply) */
#else
/* ua_dst set (the setting changed, or loaded): the taps it needs (main loop; the audio interrupt reads them) */
static void ua_route_apply(void)
{
    uint32_t s, m = 0, ch = 0, id = 1;
    for (s = 0; s < UAS_N; s++) {
        if (ua_dst[s] >= UAD_N)
            ua_dst[s] = ua_dst_def(s);
        id &= UA_MASK(s) == UAD_MASK[ua_dst_def(s)];
        if (s >= UAS_DR1 && s < UAS_RA) {
            uint32_t l = s - UAS_DR1;
            dlt_chm[l] = UA_MASK(s);
            m |= (uint32_t)(dlt_chm[l] != 0u) << l;
            ch |= dlt_chm[l];
        }
    }
    ua_dbus_on = (uint8_t)(UA_MASK(UAS_DBUS) != 0u);
    ua_mst_on = (uint8_t)(UA_MASK(UAS_MAIN) != 0u);
    ua_ret_on = (uint8_t)((UA_MASK(UAS_RA) != 0u) | (UA_MASK(UAS_RA + 1) != 0u) << 1 | (UA_MASK(UAS_RA + 2) != 0u) << 2);
    ua_lane_ch = (uint8_t)ch;
    dlt_mask = (uint16_t)m;
    ua_ident = (uint8_t)id;
}
#endif
static void ua_route_default(void)
{
    uint32_t s;
    for (s = 0; s < UAS_N; s++)
        ua_dst[s] = ua_dst_def(s);
    ua_route_apply();
}
#if FELUCCA_USB_AUDIO_PC
/* the computer takes the routing m for ms, keeps the one it has (m 0), or lets go (ms 0); -> 0: it holds none */
static int ua_host_set(const uint8_t *m, uint32_t ms, uint32_t now)
{
    uint32_t s;
    if (!m && !ua_host_on)
        return 0;
    ua_host_t0 = now, ua_host_ms = ms;
    if (m)
        for (s = 0; s < UAS_N; s++)
            ua_host_m[s] = m[s];
    ua_host_on = ms != 0u;
    if (m || !ms)
        ua_route_apply();
    return 1;
}
static void ua_host_poll(uint32_t now)          /* (each main loop pass: ed_service) */
{
    if (ua_host_on && now - ua_host_t0 >= ua_host_ms)
        (void)ua_host_set(0, 0, now);
}
#endif
