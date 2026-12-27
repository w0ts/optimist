/* SPDX-License-Identifier: GPL-3.0-only */
/* USB audio with eight capture channels (FELUCCA_USB_AUDIO_8, the builder's USB_AUDIO_8; the release only): four stereo
 * pairs, and a mixing matrix the computer may set (io/editor/ed_uamx.c, command 113). Included by ua_tap.h in place of
 * its four-channel taps; usb_audio_route.c builds the channels from it.
 *
 *   mask        each source's channels, a bit each (bit 0 = channel 1). Both bits of a pair (1+2, 3+4, 5+6, 7+8): a stereo
 *               source left and right, a mono one on both sides. One bit of a pair: a mono source as it is, a stereo one
 *               its sides to mono, (L + R) / 2; a track or a lane then its mono stem, before its pan (as with four
 *               channels). Sources on one channel add up.
 *   the pairs   T1 T2 T3 and the drum lanes have a stereo tap here: a track is what it added to the mix (its pan, and
 *               what its inserts and engine put on the sides: mix_part's own sums, after less before), a lane its share
 *               after the drum track's and its own pan. DRUMS stays mono: DRUM BUS is the drums in stereo.
 *   who sets it the user's setting (ua_dst, SYSTEM > USB AUDIO) unless the computer holds the matrix: a lease
 *               (ua_host_*), kept alive by it, never stored; when it ends the user's setting is back.
 *   the pad     while the computer holds it every channel is 12 dB lower (x 1/4), so a loud track does not clip in the
 *               16 bits a channel has with eight; the computer adds them back (the command says how many). The user's own
 *               setting has none, as with four channels.
 *   a change    crossfades over UA_MX_RAMP samples (each source from its old channels to its new ones), while playing too.
 *
 * The main loop writes ua_mx_next and asks (ua_mx_req); the audio interrupt takes it at a block's start, between two
 * crossfades, and owns everything else, so a block sees one matrix. The channels are Q17 here: Q15 x 4 without the pad,
 * x 1 with it (nothing lost to the pad before the conversion: fm1-base's optimist/core/opt_core.c opt_cap_block). */
#define UA_MX_RAMP 256u                         /* samples (5.8 ms) */
#define UA_MX_PAD 2u                            /* the pad, a shift: x 1/4 */
#if FELUCCA_USB_AUDIO_PC
_Static_assert(UA_PAD_DB == 6u * UA_MX_PAD, "the pad the command says");
#endif
_Static_assert(UA_MX_RAMP % CTL == 0 && UA_MX_RAMP == 256u, "a crossfade is whole blocks, its gain a sample a step of 1/256");

/* the matrix asked for (main loop); from power-on ua_dst_def's, asked for: with no settings record nothing else asks */
static uint8_t ua_mx_next[UAS_N] = {[UAS_T1] = 3u, [UAS_T2] = 12u, [UAS_T3] = 48u, [UAS_DBUS] = 192u}, ua_mx_npad;
static volatile uint8_t ua_mx_req = 1;          /* .. it is whole: take it */
static uint8_t ua_mx_new[UAS_N], ua_mx_old[UAS_N], ua_mx_pn, ua_mx_po;   /* the audio interrupt's: now, before; their pads */
static uint32_t ua_mx_pos = UA_MX_RAMP;         /* the crossfade: samples done at this block's start (UA_MX_RAMP: none) */
static uint8_t ua_trk_live;                     /* this block: the tracks whose stereo tap is taken */
static int32_t ua_trk[3][2][CTL] __attribute__((section(".pool")));   /* .. what each added to the mix, L R */
static int32_t ua_lane_g[DRUM_LANES][2];        /* this block: each lane's pan gains, Q12 (drums.c drums_pre) */
static int32_t ua_routed[CTL * UA_ROUTE_N];     /* the channels, interleaved, Q17: the lanes add while they render, the
                                                 * rest after the mix (usb_audio_route.c ua_route) */

typedef struct {
    const int32_t *l, *r, *m;                   /* the sides (r 0: mono), and the mono stem (0: none, the sides' sum) */
    uint32_t ss, sm;                            /* their strides */
} ua_src_t;

/* samples i0..i1 of x onto the channels of mask, x 1 << shl, with a gain of (g0 + i x dg) / 256 (dg 0: x 1). All in 32
 * bits (a source of up to 32 x full scale fits): a 64-bit product beside a load may corrupt a register (felucca-bsp
 * docs/CPU.md) */
static void ua_mx_put(const ua_src_t *x, uint32_t mask, uint32_t shl, int32_t g0, int32_t dg, uint32_t i0, uint32_t i1)
{
    uint32_t c, i;
    for (c = 0; c < UA_ROUTE_N; c++) {
        int32_t *o = ua_routed + c;
        const int32_t *a = x->l, *b = 0;
        uint32_t s = x->ss, k = 1u << shl;
        if (!((mask >> c) & 1u))
            continue;
        if (x->r && ((mask >> (c & ~1u)) & 3u) == 3u)
            a = (c & 1u) ? x->r : x->l;
        else if (x->m)
            a = x->m, s = x->sm;
        else
            b = x->r;
        for (i = i0; i < i1; i++) {
            int32_t v = (b ? (a[i * s] + b[i * s]) >> 1 : a[i * s]) * (int32_t)k;
            o[i * UA_ROUTE_N] += dg ? (v * (g0 + dg * (int32_t)i)) >> 8 : v;
        }
    }
}
/* source s, this block: on its channels, or from its old ones to its new ones during a crossfade */
static void ua_mx_src(uint32_t s, const ua_src_t *x, uint32_t i0, uint32_t i1)
{
    uint32_t mn = ua_mx_new[s], mo = ua_mx_old[s], sn = UA_MX_PAD - ua_mx_pn, so = UA_MX_PAD - ua_mx_po;
    int32_t g = (int32_t)ua_mx_pos;
    if (ua_mx_pos >= UA_MX_RAMP || (mn == mo && sn == so)) {
        ua_mx_put(x, mn, sn, 0, 0, i0, i1);
        return;
    }
    ua_mx_put(x, mn, sn, g, 1, i0, i1);
    ua_mx_put(x, mo, so, (int32_t)UA_MX_RAMP - g, -1, i0, i1);
}
/* lane ln's samples i0..i1 of b (dlt_add): its pan here (the products as drums_mix's own), the rest above */
static __attribute__((noinline)) void ua_mx_lane(uint32_t ln, const int32_t *b, uint32_t i0, uint32_t i1)
{
    int32_t l[CTL], r[CTL];
    const ua_src_t x = {l, r, b, 1u, 1u};
    uint32_t i;
    for (i = i0; i < i1; i++) {
        l[i] = (b[i] * ua_lane_g[ln][0]) >> 12;
        r[i] = (b[i] * ua_lane_g[ln][1]) >> 12;
    }
    ua_mx_src(UAS_DR1 + ln, &x, i0, i1);
}
AINL void dlt_add(uint32_t ln, const int32_t *b, uint32_t i0, uint32_t i1)
{
    if (ln < DRUM_LANES && ((dlt_live >> ln) & 1u))
        FAR(ua_mx_lane)(ln, b, i0, i1);
}

/* a block starts (fx.c capture_clear): the crossfade a block on, the matrix asked for taken, the taps it needs on */
static __attribute__((noinline)) void ua_mx_begin(uint32_t on, uint32_t n)
{
    uint32_t s, i, m = 0;
    if (ua_mx_pos < UA_MX_RAMP)
        ua_mx_pos += n;
    if (!on)
        ua_mx_pos = UA_MX_RAMP;                 /* (nobody listens: no crossfade) */
    if (ua_mx_req && ua_mx_pos >= UA_MX_RAMP) {
        for (s = 0; s < UAS_N; s++)
            ua_mx_old[s] = ua_mx_new[s], ua_mx_new[s] = ua_mx_next[s];
        ua_mx_po = ua_mx_pn, ua_mx_pn = ua_mx_npad;
        ua_mx_req = 0;
        ua_mx_pos = on ? 0u : UA_MX_RAMP;
    }
    for (s = 0; s < UAS_N; s++)
        if (ua_mx_new[s] || (ua_mx_pos < UA_MX_RAMP && ua_mx_old[s]))
            m |= 1u << s;
    ua_dbus_on = (uint8_t)(m >> UAS_DBUS & 1u);
    ua_mst_on = (uint8_t)(m >> UAS_MAIN & 1u);
    ua_ret_on = (uint8_t)(m >> UAS_RA & 7u);
    dlt_mask = (uint16_t)(m >> UAS_DR1 & ((1u << DRUM_LANES) - 1u));
    ua_trk_live = (uint8_t)(on ? m >> UAS_T1 & 7u : 0u);
    if (!on)
        return;
    for (i = 0; i < n * UA_ROUTE_N; i++)
        ua_routed[i] = 0;
    for (s = 0; s < 3u; s++)
        if (ua_trk_live >> s & 1u)
            for (i = 0; i < n; i++)
                ua_trk[s][0][i] = ua_trk[s][1][i] = 0;   /* (a silent track adds nothing: mix_part leaves before its tap) */
}
AINL void dlt_block(uint32_t on, uint32_t n)
{
    FAR(ua_mx_begin)(on, n);
    dlt_live = on ? dlt_mask : 0u;
    ua_dbus_live = (uint8_t)(on && ua_dbus_on);
    ua_mst_live = (uint8_t)(on && ua_mst_on);
}
/* track k's stereo tap (fx.c mix_part): the mix's sums before it adds (end 0), then what it added (end 1) */
AINL void ua_trk_tap(uint32_t k, const int32_t *l, const int32_t *r, uint32_t n, uint32_t end)
{
    uint32_t i;
    if (k >= 3u || !(ua_trk_live >> k & 1u))
        return;
    for (i = 0; i < n; i++) {
        ua_trk[k][0][i] = end ? l[i] - ua_trk[k][0][i] : l[i];
        ua_trk[k][1][i] = end ? r[i] - ua_trk[k][1][i] : r[i];
    }
}

/* the matrix set: the computer's while it holds it (USB_AUDIO_PC), else the setting (main loop) */
static void ua_route_apply(void)
{
    uint32_t s;
    ua_mx_req = 0;                              /* (the interrupt leaves a half-written one alone) */
    __asm__ volatile("" ::: "memory");
    for (s = 0; s < UAS_N; s++) {
        if (ua_dst[s] >= UAD_N)
            ua_dst[s] = ua_dst_def(s);
        ua_mx_next[s] = UA_MASK(s);
    }
    ua_mx_npad = UA_HOST_ON ? UA_MX_PAD : 0u;
    __asm__ volatile("" ::: "memory");
    ua_mx_req = 1;
}
