/* SPDX-License-Identifier: GPL-3.0-only */
/* USB audio with eight channels (USB_AUDIO_8: io/usb/ua_mx.h, io/editor/ed_uamx.c), through the real mixer: a track's
 * pair is what it alone puts in the mix (its pan, its sides), a lane's pair too; the default setting; the matrix the
 * computer sets with command 113 (whole, crossfaded without a step, 12 dB lower), its lease, and the setting back after. */
#include <assert.h>
#include <math.h>
#include <sys/wait.h>
#include <unistd.h>
#undef FELUCCA_USB_AUDIO
#define FELUCCA_USB_AUDIO 1
#undef FELUCCA_USB_AUDIO_8
#define FELUCCA_USB_AUDIO_8 1
#undef FELUCCA_USB_AUDIO_PC
#define FELUCCA_USB_AUDIO_PC 1
#define UA_CAP_24                                                /* (as fm1-base's opt_core.c) */
#define main hostsim_main
#include "hostsim.c"
#undef main
static uint8_t rep[256];
static uint32_t rn;
static void ed_b(uint32_t v) { assert(rn < sizeof rep); rep[rn++] = (uint8_t)(v & 127u); }
#include "../firmware/src/io/editor/ed_uamx.c"
#define UAMX(...) ({ const uint8_t a_[] = {__VA_ARGS__}; rn = 0; ed_uamx(113, a_, sizeof a_); })

static void setup(void)
{
    host_tracks_init();
    for (uint32_t k = 0; k < NPART; k++) host_preset(&trk[k], 0, 5);
    memset(drums.v, 0, sizeof drums.v);
    drums.tail = 0, dgl.on = 0;
    song.solo = 0;
    ua_host_on = 0;
    ua_route_default();
}
static const int32_t *block(int32_t *out)
{
    mix_block(out, CTL);
    return ua_route(out, CTL);
}
static void settle(void) { int32_t o[CTL * 2]; for (uint32_t b = 0; b < UA_MX_RAMP / CTL + 2u; b++) (void)block(o); }
static uint32_t set_masks(const uint8_t *m, uint32_t lease)     /* the SET frame; -> its rc */
{
    uint8_t a[3 + 2 * UAS_N] = {1, (uint8_t)lease, UAS_N};
    for (uint32_t s = 0; s < UAS_N; s++) a[3 + 2 * s] = m[s] & 127u, a[4 + 2 * s] = m[s] >> 7;
    rn = 0;
    assert(ed_uamx(113, a, sizeof a) && rn == 3 && rep[0] == 1);
    return rep[1];
}

/* the default: T1 T2 T3 a pair each, panned, and nothing of one in another */
static void test_default(void)
{
    int32_t out[CTL * 2];
    uint64_t e[8] = {0};
    setup();
    trk[0].p[P_PAN] = -64, trk[1].p[P_PAN] = 63;               /* T1 hard left, T2 hard right; T3 silent */
    trk_note_on(&trk[0], 48, 100), trk_note_on(&trk[1], 55, 100);
    settle();
    for (uint32_t b = 0; b < 200; b++) {
        const int32_t *f = block(out);
        for (uint32_t i = 0; i < CTL * 8; i++) e[i & 7] += (uint64_t)llabs(f[i]);
    }
    for (int c = 0; c < 8; c++) printf("  ch%d %llu\n", c + 1, (unsigned long long)e[c]);
    assert(e[0] > 1000000 && e[3] > 1000000);
    assert(e[1] * 50 < e[0] && e[2] * 50 < e[3]);
    assert(!e[4] && !e[5] && !e[6] && !e[7]);
}
/* the three tracks' pairs add up to the dry mix, both sides, sample for sample (nothing left out, nothing twice) */
static void test_track_is_its_share(void)
{
    int32_t out[CTL * 2];
    uint64_t e = 0;
    setup();
    for (uint32_t k = 0; k < NPART; k++) {
        trk[k].p[P_REV] = trk[k].p[P_DLY] = trk[k].p[P_CHOR] = 0;
        trk[k].p[P_PAN] = (int16_t)(-40 + 40 * (int)k);
        trk_note_on(&trk[k], 48 + 7 * k, 100);
    }
    settle();
    for (uint32_t b = 0; b < 100; b++) {
        (void)block(out);
        for (uint32_t i = 0; i < CTL; i++) {
            int32_t l = 0, r = 0;
            for (uint32_t k = 0; k < 3; k++) l += ua_trk[k][0][i], r += ua_trk[k][1][i], e += (uint64_t)llabs(ua_trk[k][0][i]);
            assert(ua_routed[i * 8 + 0] == ua_trk[0][0][i] * 4 && ua_routed[i * 8 + 5] == ua_trk[2][1][i] * 4);
            assert(l == mix_l[i] && r == mix_r[i]);
        }
    }
    assert(e);
}
static void test_lanes(void)
{
    int32_t out[CTL * 2];
    uint32_t la = lane_of_note(36), lb = lane_of_note(38);
    uint8_t m[UAS_N] = {0};
    uint64_t a = 0, b2 = 0, bl = 0, br = 0;
    setup();
    dlm_pan[lb] = 63;
    m[UAS_DR1 + la] = 3, m[UAS_DR1 + lb] = 12;
    assert(!set_masks(m, 50));
    settle();
    drum_on(36, 110), drum_on(38, 110);
    for (uint32_t b = 0; b < 300; b++) {
        const int32_t *f = block(out);
        for (uint32_t i = 0; i < CTL; i++) {
            a += llabs(f[i * 8]), b2 += llabs(f[i * 8 + 1]);
            bl += llabs(f[i * 8 + 2]), br += llabs(f[i * 8 + 3]);
            assert(!f[i * 8 + 4] && !f[i * 8 + 7]);
        }
    }
    printf("  lanes: kick L %llu R %llu, snare (right) L %llu R %llu\n", (unsigned long long)a, (unsigned long long)b2, (unsigned long long)bl, (unsigned long long)br);
    assert(a && a == b2 && br > 4 * (bl + 1));
    dlm_pan[lb] = 0;
}
/* a change while a steady note plays: no step larger than the sound's own, both ways, with the pad's change in it */
static void test_change(void)
{
    int32_t out[CTL * 2], last = 0, own = 0, got = 0;
    uint8_t m[UAS_N] = {0};
    setup();
    trk_note_on(&trk[0], 48, 100);
    settle();
    m[UAS_T1] = 0;
    for (uint32_t b = 0; b < 600; b++) {
        if (b == 200) assert(!set_masks(m, 100));             /* T1 to nothing */
        if (b == 400) assert(UAMX(3) && !rep[1]);             /* .. and back */
        const int32_t *f = block(out);
        for (uint32_t i = 0; i < CTL; i++) {
            int32_t d = abs(f[i * 8] - last);
            last = f[i * 8];
            if (b > 1 && b < 200) own = d > own ? d : own;
            if (b >= 200) got = d > got ? d : got;
            if (b > 220 && b < 400) assert(!f[i * 8]);
        }
    }
    printf("  step: the sound's own %d, over the changes %d\n", own, got);
    assert(got <= own + own / 8);
}
static void test_power_on(void)                                  /* (no settings record: nothing applies the setting) */
{
    int32_t out[CTL * 2];
    uint64_t e = 0;
    host_tracks_init();
    host_preset(&trk[0], 0, 5);
    trk_note_on(&trk[0], 48, 100);
    for (uint32_t b = 0; b < 100; b++) {
        const int32_t *f = block(out);
        for (uint32_t i = 0; i < CTL; i++) e += (uint64_t)llabs(f[i * 8]) + (uint64_t)llabs(f[i * 8 + 1]);
    }
    assert(e > 1000000);
    for (uint32_t s = 0; s < UAS_N; s++) assert(ua_mx_new[s] == UAD_MASK[ua_dst_def(s)] && ua_dst[s] == ua_dst_def(s));
}
/* the level: full scale is 131072 with the pad and without; clips counted only while held, on their channel */
static void test_level(void)
{
    int32_t out[CTL * 2];
    uint8_t m[UAS_N];
    memset(m, 3, sizeof m);                                      /* (everything on 1+2: over full scale) */
    assert(ua_cap24(131071) == 131071 * 64 && ua_cap24(200000) == 131071 * 64 && ua_cap24(-200000) == -8388608);
    setup();
    for (uint32_t k = 0; k < NPART; k++) trk_note_on(&trk[k], 48 + 7 * k, 100);
    settle();
    assert(!ua_clips[0]);
    assert(!set_masks(m, 50));
    for (uint32_t b = 0; b < 400; b++) {
        if (b % 40 == 0) drum_on(36, 127), drum_on(38, 127);
        (void)block(out);
    }
    printf("  clipped on 1+2, held: %u %u\n", ua_clips[0], ua_clips[1]);
    assert(ua_clips[0] && !ua_clips[2] && !ua_clips[7]);
}
static void test_command(void)
{
    int32_t out[CTL * 2];
    uint8_t m[UAS_N] = {0};
    setup();
    settle();
    assert(UAMX(0) && rep[0] == 0 && rep[2] == 1 && rep[3] == 8 && rep[4] == 16 && !(rep[5] & 4) && !rep[6] && rep[7] == 12);
    assert(rep[8 + 24] == UAS_N && rn == 8u + 24u + 1u + 3u * UAS_N);
    assert(rep[33 + 3 * UAS_T1 + 1] == 3 && rep[33 + 3 * UAS_DBUS + 1] == 64 && rep[33 + 3 * UAS_DBUS + 2] == 1);
    assert(rep[33 + 3 * UAS_DRUMS] == 0 && rep[33 + 3 * UAS_RA] == 1);
    assert(UAMX(2, 50) && rep[1] == 1);                       /* KEEP of nothing */
    m[UAS_T1] = 3, m[UAS_MAIN] = 0xC0;
    trk_note_on(&trk[0], 48, 100);
    int32_t q = 0, p = 0;
    for (uint32_t b = 0; b < 40; b++) { (void)block(out); }
    q = ua_mx_pn;
    assert(!set_masks(m, 50) && (rep[2] & 4));
    settle();
    p = ua_mx_pn;
    assert(q == 0 && p == 2);
    (void)block(out);
    for (uint32_t i = 0; i < CTL; i++) assert(ua_routed[i * 8] == ua_trk[0][0][i]);   /* 12 dB lower */
    assert(UAMX(0) && (rep[5] & 4) && rep[6] == 50 && rep[7] == 12 && rep[33 + 3 * UAS_T1 + 1] == 3 && rep[33 + 2] == 1);
    fm1_ms += 4900; ua_host_poll(fm1_ms); assert(ua_host_on);
    assert(UAMX(2, 50) && !rep[1]);
    fm1_ms += 4900; ua_host_poll(fm1_ms); assert(ua_host_on);
    fm1_ms += 200; ua_host_poll(fm1_ms); assert(!ua_host_on);
    settle();
    assert(!ua_mx_pn && ua_mx_new[UAS_T1] == 3 && ua_mx_new[UAS_DBUS] == 192 && !ua_mx_new[UAS_MAIN]);
    assert(UAMX(2, 50) && rep[1] == 1);
    assert(!UAMX(1, 0, 0) && !UAMX(1, 50, UAS_N + 1) && !UAMX(1, 50, 2, 1, 0, 1) && !UAMX(1, 50, 1, 1, 2) && !UAMX(4) && !UAMX(2));
    fm1_ms = 0xFFFFFF00u;                                     /* (the clock wraps inside a lease) */
    assert(!set_masks(m, 50));
    fm1_ms += 4000; ua_host_poll(fm1_ms); assert(ua_host_on);
    fm1_ms += 1100; ua_host_poll(fm1_ms); assert(!ua_host_on);
}
/* each from power-on: no voice, no FX tail of another in the mix's sums */
static void fresh(void (*t)(void))
{
    int st;
    pid_t c;
    fflush(stdout);
    if (!(c = fork())) {
        t();
        fflush(stdout);
        _exit(0);
    }
    assert(c > 0 && waitpid(c, &st, 0) == c && WIFEXITED(st) && !WEXITSTATUS(st));
}
int main(void)
{
    fresh(test_power_on);
    fresh(test_default);
    fresh(test_track_is_its_share);
    fresh(test_lanes);
    fresh(test_change);
    fresh(test_level);
    fresh(test_command);
    puts("USB audio matrix: ok");
    return 0;
}
