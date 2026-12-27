/* SPDX-License-Identifier: GPL-3.0-only */
/* USB audio's routing held by the computer (USB_AUDIO_PC: io/usb/ua_tap.h ua_host_*, io/editor/ed_uamx.c command 113),
 * through the real mixer: what a SET puts on each channel, the lease, the user's setting untouched and back after it, the
 * frames refused, the clip counts; the mix itself the same. */
#include <assert.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#undef FELUCCA_USB_AUDIO
#define FELUCCA_USB_AUDIO 1
#undef FELUCCA_USB_AUDIO_PC
#define FELUCCA_USB_AUDIO_PC 1
#ifndef PC16
#define UA_CAP_24                                                /* (as fm1-base's opt_core.c; -DPC16: the 16-bit capture) */
#endif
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
    drums.tail = 0, dgl.on = 0, ua_host_on = 0;
    ua_route_default();
    for (uint32_t k = 0; k < NPART; k++) trk_note_on(&trk[k], 48 + 7 * k, 100);
    drum_on(36, 110), drum_on(38, 110);
}
static const int32_t *block(int32_t *out) { mix_block(out, CTL); return ua_route(out, CTL); }
static int set(const uint8_t *m, uint32_t n, uint32_t lease)    /* the SET frame; -> answered */
{
    uint8_t a[3 + 2 * 64] = {1, (uint8_t)lease, (uint8_t)n};
    for (uint32_t s = 0; s < n; s++) a[3 + 2 * s] = m[s] & 127u, a[4 + 2 * s] = m[s] >> 7;
    rn = 0;
    return ed_uamx(113, a, 3 + 2 * n);
}

static void test_masks(void)
{
    int32_t out[CTL * 2];
    uint8_t m[UAS_N] = {0};
    uint32_t la = lane_of_note(36), lb = lane_of_note(38);
    uint64_t e = 0, ln = 0;
    setup();
    m[UAS_MAIN] = 3, m[UAS_DBUS] = 9, m[UAS_T1] = 5, m[UAS_T3] = 2, m[UAS_DR1 + la] = 8, m[UAS_DR1 + lb] = 4;
    assert(set(m, UAS_N, 50) && rn == 3 && rep[0] == 1 && !rep[1] && (rep[2] & 4u));
    for (uint32_t b = 0; b < 200; b++) {
        const int32_t *f = block(out);
        for (uint32_t i = 0; i < CTL; i++) {
            const int32_t *x = f + 4 * i, *s = track_capture + i * NTRK, d = (ua_dbus[0][i] + ua_dbus[1][i]) >> 1;
            assert(x[0] == ua_mst[2 * i] + d + s[0]);           /* the master's left, the drum bus on 1 and 4: its sum on both */
            assert(x[1] == ua_mst[2 * i + 1] + s[2]);
            assert(x[2] == s[0] + dlt_buf[2][i] && x[3] == d + dlt_buf[3][i]);
            e += (uint64_t)llabs(x[0]), ln += (uint64_t)llabs(dlt_buf[2][i]) + (uint64_t)llabs(dlt_buf[3][i]);
        }
    }
    assert(e && ln);
    memset(m, 0, sizeof m), m[UAS_MAIN] = 15;                    /* every channel: left right left right */
    assert(set(m, 1, 50));
    for (uint32_t b = 0; b < 20; b++) {
        const int32_t *f = block(out);
        for (uint32_t i = 0; i < CTL * 4; i++) assert(f[i] == ua_mst[2 * (i / 4) + (i & 1u)]);
    }
}
/* the lease: kept, ended, let go; the setting never written, back after, and no routing (no copy) when it is the default */
static void test_lease(void)
{
    int32_t out[CTL * 2];
    uint8_t m[UAS_N] = {[UAS_T2] = 1};
    fm1_ms = 0xFFFFFF00u;                                        /* (over the clock's wrap) */
    setup();
    ua_dst[UAS_T1] = UAD_34, ua_route_apply();
    assert(UAMX(2, 50) && rep[1] == 1 && UAMX(3) && rep[1] == 1);   /* nothing held */
    assert(set(m, UAS_N, 50));
    fm1_ms += 4999, ua_host_poll(fm1_ms);
    assert(ua_host_on && UAMX(2, 20) && !rep[1] && UAMX(0) && rep[6] == 20);
    fm1_ms += 1999, ua_host_poll(fm1_ms);
    assert(ua_host_on);
    fm1_ms += 1, ua_host_poll(fm1_ms);
    assert(!ua_host_on && ua_dst[UAS_T1] == UAD_34 && UA_MASK(UAS_T1) == 12u && UA_MASK(UAS_T2) == 2u);
    assert(UAMX(2, 50) && rep[1] == 1);                          /* too late: SET again */
    ua_route_default();
    assert(set(m, UAS_N, 1) && !ua_ident && block(out) != track_capture);
    assert(UAMX(3) && !rep[1] && !ua_host_on && ua_ident && block(out) == track_capture);
}
static void test_get(void)
{
    uint8_t m[UAS_N] = {[UAS_DRUMS] = 8, [UAS_T1] = 1};
    setup();
    assert(UAMX(0) && rn == 8 + 12 + 1 + 3 * UAS_N && !rep[0] && !rep[1] && rep[2] == 1 && rep[3] == 4 && rep[4] == 24);
    assert(!(rep[5] & 4u) && !rep[6] && rep[7] == UA_PAD_DB && rep[20] == UAS_N);
    for (uint32_t s = 0; s < UAS_N; s++) {
        const uint8_t *r = rep + 21 + 3 * s;
        assert(r[0] == (s == UAS_MAIN || s == UAS_DBUS || s >= UAS_RA) && !r[2]);
        assert(r[1] == (s >= UAS_T1 && s <= UAS_DRUMS ? 1u << (s - UAS_T1) : 0u));
    }
    assert(set(m, UAS_N, 50) && UAMX(0) && (rep[5] & 4u) && rep[6] == 50 && rep[21 + 3 * UAS_T1 + 1] == 1 && !rep[21 + 3 * UAS_T2 + 1]);
}
/* refused, and what is held stays: a bad op, lease, count, a channel there is not, a short frame, another command */
static void test_refused(void)
{
    uint8_t m[UAS_N + 1] = {[UAS_T1] = 1}, b[UAS_N] = {[UAS_T2] = 16}, h[UAS_N] = {[UAS_T2] = 128};
    const uint8_t cut[] = {1, 50, 2, 1, 0, 1};
    setup();
    assert(set(m, UAS_N, 50));
    rn = 0;
    assert(!UAMX(4) && !UAMX(1) && !UAMX(2) && !UAMX(2, 0) && !UAMX(1, 0, 0) && !set(m, UAS_N + 1, 50) && !set(b, UAS_N, 50));
    assert(!set(h, UAS_N, 50) && !ed_uamx(113, cut, sizeof cut) && !ed_uamx(113, cut, 0) && !ed_uamx(112, cut, 1) && !rn);
    assert(ua_host_on && ua_host_m[UAS_T1] == 1 && !ua_host_m[UAS_T2]);
}
/* clips counted on the channel that has them, only while held; the mix the same with a routing as without (each run in a
 * process of its own, from the same start) */
#define RUN (300u * CTL * 2u)
static void run_mix(int32_t *o, int held)
{
    uint8_t m[UAS_N];
    uint32_t c0;
    pid_t p = fork();
    int st = 1;
    assert(p >= 0);
    if (p) {
        assert(waitpid(p, &st, 0) == p && !st);
        return;
    }
    memset(m, 1, sizeof m);                                      /* (everything on 1: over full scale) */
    setup();
    assert(!held || set(m, UAS_N, 50));
    for (uint32_t i = 0; i < 300; i++) (void)block(o + i * CTL * 2);
    c0 = ua_clips[0];
    assert((c0 != 0u) == (held != 0) && !ua_clips[1] && !ua_clips[2] && !ua_clips[3]);
    if (held) {
        printf("  clipped on 1: %u of %u\n", c0, 300 * CTL);
        assert(UAMX(0) && (uint32_t)(rep[8] | rep[9] << 7 | rep[10] << 14) == c0 && UAMX(3));
        (void)block(o);
        assert(ua_clips[0] == c0);
        fflush(stdout);
    }
    _exit(0);
}
static void test_clips_and_mix(void)
{
    int32_t *o = mmap(0, 3 * RUN * sizeof *o, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
    uint64_t e = 0;
    assert(o != MAP_FAILED);
    run_mix(o, 0), run_mix(o + RUN, 0), run_mix(o + 2 * RUN, 1);
    assert(!memcmp(o, o + RUN, RUN * sizeof *o));                /* (the control: two runs without it are the same) */
    assert(!memcmp(o + CTL * 2, o + 2 * RUN + CTL * 2, (RUN - CTL * 2) * sizeof *o));   /* (its first block was written over) */
    for (uint32_t i = 0; i < RUN; i++) e += (uint64_t)llabs(o[i]);
    assert(e);
}
/* the level while held: a quarter, exactly, every bit of the 16 kept; the user's own routing as it always was */
static void test_pad(void)
{
#ifdef UA_CAP_24
    uint8_t m[UAS_N] = {[UAS_T1] = 1};
    setup();
    assert(ua_cap24(40000) == 32767 * 256 && ua_cap24(-32768) == -8388608 && ua_cap24(5) == 1280);
    assert(set(m, UAS_N, 50) && UAMX(0) && rep[7] == 12);
    for (int32_t v = -32768; v < 32768; v += 7) assert(ua_cap24(v) * 4 == v * 256);
    assert(ua_cap24(131071) == 131071 * 64 && ua_cap24(200000) == 131071 * 64 && ua_cap24(-200000) == -8388608);
    assert(UAMX(3) && ua_cap24(5) == 1280);
#else
    assert(!UA_PAD_DB);
#endif
}
int main(int argc, char **argv)                                 /* (a test a process: hostsim's state is not all reset) */
{
    static void (*const T[])(void) = {test_masks, test_lease, test_get, test_refused, test_pad, test_clips_and_mix};
    uint32_t i;
    track_capture_on = 1;
    if (argc > 1) return T[atoi(argv[1])](), 0;
    for (i = 0; i < sizeof T / sizeof T[0]; i++) {
        char c[600];
        snprintf(c, sizeof c, "'%s' %u", argv[0], i);
        if (system(c)) return printf("test %u failed\n", i), 1;
    }
    puts("USB audio's routing held by the computer: ok");
    return 0;
}
