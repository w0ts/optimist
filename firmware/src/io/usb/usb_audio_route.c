/* SPDX-License-Identifier: GPL-3.0-only */
/* The four capture channels built from the sources routed to them (ua_tap.h: the list, the tap points, the defaults). In
 * the audio interrupt, once a mix block, before the USB service is held off (audio.c ua_block): nothing is added to the
 * USB poll or its interrupt. The default routing (T1 T2 T3 DRUMS on 1 2 3 4) is no work at all: the stems go out as they
 * always did (the emulator's USB audio test taps them at ua_audio's entry). Included by usb.c after usb_audio_stream.c.
 * tests/usb_audio_route_test.c. */
_Static_assert(FELUCCA_USB_AUDIO_8 || UA_ROUTE_N == UA_CAP_CHANNELS, "a capture channel a bit of a destination");
#if !FELUCCA_USB_AUDIO_8
static int32_t ua_routed[CTL * UA_CAP_CHANNELS];
#endif

/* the names (SYSTEM > USB AUDIO's lines: the source the name, its channels the value; at most 13 characters) */
_Static_assert(DRUM_LANES <= 16, "a name for each drum lane");
static const char *ua_src_name(uint32_t v)             /* (flash only: no RAM a name, the lines' labels point here) */
{
    static const char *const N[UAS_DR1 + 16] = {"MASTER", "T1", "T2", "T3", TRK4_NAME, "DRUM BUS", "DR1", "DR2", "DR3", "DR4",
                                                "DR5", "DR6", "DR7", "DR8", "DR9", "DR10", "DR11", "DR12", "DR13", "DR14",
                                                "DR15", "DR16"};
    static const char *const R[3] = {"RET A", "RET B", "RET C"};   /* (the returns by their slot: ua_tap.h) */
    return v >= UAS_RA && v < UAS_N ? R[v - UAS_RA] : N[v < UAS_RA ? v : 0u];
}
static const char *ua_dst_name(uint32_t d)
{
#if FELUCCA_USB_AUDIO_8
    static const char *const N[UAD_N] = {"NONE", "1", "2", "1+2", "3", "4", "3+4", "5", "6", "5+6", "7", "8", "7+8"};
#else
    static const char *const N[UAD_N] = {"NONE", "1", "2", "1+2", "3", "4", "3+4"};
#endif
    return N[d % UAD_N];
}

/* the mono sum: (l + r) / 2, each side x 0.5 (-6.02 dB) exactly, >> 1 (a floor: toward minus infinity). Two Q15
 * sides give a Q15 sum: it never clips */
AINL int32_t ua_sum(int32_t l, int32_t r) { return (l + r) >> 1; }

/* .. while the computer holds the routing: each channel's samples over full scale counted */
AINL void ua_count_clips(uint32_t n)
{
#if FELUCCA_USB_AUDIO_PC
    uint32_t c;
    if (ua_host_on)
        for (c = 0; c < UA_ROUTE_N * n; c++)
            ua_clips[c % UA_ROUTE_N] += (uint32_t)(ua_routed[c] + UA_CAP_FULL) > 2u * UA_CAP_FULL - 1u;
#else
    (void)n;
#endif
}

#if FELUCCA_USB_AUDIO_8
/* the eight channels' frames of this mix block (ua_mx.h): the lanes are in ua_routed (they added while they rendered),
 * every other source on a channel after the mix. Q17, not clipped. In the audio interrupt, after mix_block */
static __attribute__((noinline)) const int32_t *ua_route(const int32_t *out, uint32_t n)
{
    uint32_t s, k;
    (void)out;
    for (s = 0; s < UAS_N; s++) {
        ua_src_t x = {0, 0, 0, 1u, NTRK};
        if (!(ua_mx_new[s] | ua_mx_old[s]) || (s >= UAS_DR1 && s < UAS_RA))
            continue;
        if (s == UAS_MAIN) {
            x.l = ua_mst, x.r = ua_mst + 1, x.ss = 2u;
        } else if (s == UAS_DBUS) {
            x.l = ua_dbus[0], x.r = ua_dbus[1];
        } else if (s == UAS_DRUMS) {
            x.l = track_capture + TRK_DRUM, x.ss = NTRK;
        } else if (s >= UAS_RA) {
            k = ua_ret_ln[s - UAS_RA];
            if (k > 2u)
                continue;                               /* (an empty return: silence) */
            x.l = ua_ret[k][0], x.r = ua_ret[k][1];
        } else {
            k = s - UAS_T1;
            x.l = ua_trk[k][0], x.r = ua_trk[k][1], x.m = track_capture + k;
        }
        ua_mx_src(s, &x, 0u, n);
    }
    ua_count_clips(n);
    return ua_routed;
}
#else
/* n samples added into o (stride os): a, b a source's sides with their strides; how: 1 a, 2 the sum (L + R) / 2 */
static void ua_add(int32_t *o, uint32_t os, const int32_t *a, uint32_t sa, const int32_t *b, uint32_t sb, uint32_t how,
                   uint32_t n)
{
    uint32_t i;
    if (how == 1u)                                      /* (one loop a kind: no test a sample) */
        for (i = 0; i < n; i++)
            o[i * os] += a[i * sa];
    else
        for (i = 0; i < n; i++)
            o[i * os] += ua_sum(a[i * sa], b[i * sb]);
}

/* THE SOURCE MAPPER, output-agnostic (the device-mode capture below is one consumer; a USB host-mode output to a 4-output
 * sound card can be another): channel c (0..UA_ROUTE_N-1) of this mix block, n samples (Q15 scale, int32, not clipped)
 * into o with stride os: the lanes routed to it (dlt_buf, summed as they rendered), then every other source on it. The
 * master in ua_mst (stereo interleaved, Q15: fx.c ua_mst_out, the output stage at full volume, never the knob's), the stems in
 * track_capture, the drum bus in ua_dbus, the returns in ua_ret (live only while dlt_block / ua_ret_block were told the
 * channels are taken). In the audio interrupt, after mix_block */
static void ua_route_ch(uint32_t c, int32_t *o, uint32_t os, uint32_t n)
{
    uint32_t s, i, bit = 1u << c;
    if (dlt_live && (ua_lane_ch & bit))
        for (i = 0; i < n; i++)
            o[i * os] = dlt_buf[c % UA_ROUTE_N][i];
    else
        for (i = 0; i < n; i++)
            o[i * os] = 0;
    for (s = 0; s < UAS_N; s++) {
        uint32_t m, sa = 1u, sb = 1u, how = 1u, j;
        const int32_t *a, *b = 0;
        if (s == UAS_DR1) {                             /* (the lanes: in dlt_buf, above) */
            if (!ua_ret_live)
                break;                                  /* (no return taken this block) */
            s = UAS_RA;
        }
        if (!((m = UA_MASK(s)) & bit))
            continue;
        if (s == UAS_MAIN || s == UAS_DBUS || s >= UAS_RA) {   /* stereo: L / R on a pair, else the sum */
            j = s >= UAS_RA ? ua_ret_ln[(s - UAS_RA) % 3u] : 0u;
            if ((s == UAS_DBUS && !ua_dbus_live) || (s == UAS_MAIN && !ua_mst_live) || j >= 3u)
                continue;                               /* (the bus or the return not taken this block: nothing in it) */
            a = s == UAS_MAIN ? ua_mst : s == UAS_DBUS ? ua_dbus[0] : ua_ret[j][0];
            b = s == UAS_MAIN ? ua_mst + 1 : s == UAS_DBUS ? ua_dbus[1] : ua_ret[j][1];
            sa = sb = s == UAS_MAIN ? 2u : 1u;
            if ((m >> (c & 2u) & 3u) == 3u) {               /* (both of this channel's pair) */
                if (bit & 10u)                          /* (the pair's second channel: the right side) */
                    a = b;
            } else {
                how = 2u;
            }
        } else {
            a = track_capture + (s - UAS_T1), sa = NTRK;   /* (a stem: T1 T2 T3 DRUMS, mono) */
        }
        ua_add(o, os, a, sa, b, sb, how, n);
    }
}
/* the four channels into four mono buffers (a consumer that wants them apart) */
static void ua_route_block(int32_t *const ch[UA_ROUTE_N], uint32_t n)
{
    uint32_t c;
    for (c = 0; c < UA_ROUTE_N; c++)
        ua_route_ch(c, ch[c], 1u, n);
}

/* the consumer here: the device-mode capture's frames (interleaved, UA_CAP_CHANNELS a frame, as ua_audio takes them);
 * the default routing: the stems' own buffer, no work. out: the block's output after the volume (core/audio.c ua_block,
 * fm1-base's optimist/core/opt_core.c opt_cap_block hand it): not a source any more, MASTER is ua_mst */
static __attribute__((noinline)) const int32_t *ua_route(const int32_t *out, uint32_t n)
{
    uint32_t c;
    (void)out;
    if (ua_ident && !UA_HOST_ON)                        /* (the computer's: always through here, its clips counted) */
        return track_capture;
    for (c = 0; c < UA_CAP_CHANNELS; c++)
        ua_route_ch(c, ua_routed + c, UA_CAP_CHANNELS, n);
    ua_count_clips(n);
    return ua_routed;
}
#endif

#ifdef UA_CAP_24
/* a sample of ua_route's frames as the 24 bits the computer gets. While the computer holds the routing, UA_PAD_DB lower (the
 * User, 2026-12-27: sources added up on a channel clipped): the 16-bit value two places down in the 24, no bit of it lost */
AINL int32_t ua_cap24(int32_t v)
{
#if FELUCCA_USB_AUDIO_8                                 /* (ua_mx.h: full scale is 131072 always, the pad in it) */
    return clamp(v, -131072, 131071) * 64;
#elif FELUCCA_USB_AUDIO_PC
    if (ua_host_on)
        return clamp(v, -(int32_t)UA_CAP_FULL, (int32_t)UA_CAP_FULL - 1) * 64;
#endif
    return clamp(v, -32768, 32767) * 256;
}
#endif

/* the setting: source s's channels stepped st (> 0 right; 0: YES, round), then applied */
static void ua_dst_step(uint32_t s, int32_t st)
{
    int32_t v = ua_dst[s % UAS_N];
    v = st ? clamp(v + (st > 0 ? 1 : -1), 0, UAD_N - 1) : (v >= UAD_N - 1 ? 0 : v + 1);
    ua_dst[s % UAS_N] = (uint8_t)v;
    ua_route_apply();
}
