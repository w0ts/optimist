/* SPDX-License-Identifier: GPL-3.0-only */
/* Editor protocol: USB audio's routing, held by the computer (io/usb/ua_tap.h ua_host_*; site/EDITOR_PROTOCOL.md "USB audio
 * matrix"). Included by editor.c and ed_lite.c; only with FELUCCA_USB_AUDIO_PC, said by INFO's
 * name opti_uamx_1.
 *   113 UAMX  op ..
 *       0 GET                      -> 0, 0, version, channels, bits, flags, lease, pad, clips, n, n sources
 *       1 SET   lease, n, n masks  -> 1, rc, flags: the computer holds the matrix, whole, for lease x 100 ms
 *       2 KEEP  lease              -> 2, rc, flags: .. for lease x 100 ms from now
 *       3 RELEASE                  -> 3, rc, flags: the user's setting is back
 *       flags: bit 0 the sequencer plays, 1 the computer records, 2 the computer holds the matrix. lease: what is left,
 *       x 100 ms. pad: dB every channel is lowered by while the computer
 *       holds the matrix (12: exactly a quarter; 0: none). clips: each channel's clipped samples while the
 *       computer held it, 3 x 7 bits each, wrapping. a source: kind (0 mono, 1 stereo), its mask 2 x 7 bits (bit 0 =
 *       channel 1), in the order of ua_tap.h's UAS_*: MASTER T1 T2 T3 DRUMS DRUMBUS DR1.. RETA RETB RETC; later ones
 *       come at the end. rc: 0 done, 1 the computer does not hold it (its lease ended: SET again). A SET of fewer
 *       sources leaves the rest on no channel; a bad op, lease, n or mask: no reply. Nothing here is stored. */
#if FELUCCA_USB_AUDIO && FELUCCA_USB_AUDIO_PC
#include "ed_reply.h"
enum { ED_UAMX = 113, ED_UAMX_VERSION = 1 };
static uint32_t ed_uamx_flags(void)
{
    return (uint32_t)(song.playing != 0) | (uint32_t)(track_capture_on != 0) << 1 | (uint32_t)(ua_host_on != 0) << 2;
}
static int ed_uamx(uint32_t cmd, const uint8_t *a, uint32_t na)
{
    uint8_t m[UAS_N] = {0};
    uint32_t op = na ? a[0] : 127u, s, left = 0, rc = 0;
    if (cmd != ED_UAMX || op > 3u || ((op == 1u || op == 2u) && (na < 2u || !a[1])))
        return 0;
    ua_host_poll(fm1_ms);                                 /* (a lease that ended before this pass's poll) */
    if (op == 0u) {
        if (ua_host_on)
            left = (ua_host_ms - (fm1_ms - ua_host_t0) + 99u) / 100u;
        ed_b4(0, 0, ED_UAMX_VERSION, UA_ROUTE_N);
        ed_b4(UA_ROUTE_N == 8u ? 16 : 24, ed_uamx_flags(), left, UA_PAD_DB);
        for (s = 0; s < UA_ROUTE_N; s++)
            ed_b32(ua_clips[s] & 0x1FFFFFu, 3);
        ed_b(UAS_N);
        for (s = 0; s < UAS_N; s++) {
            uint32_t k = UA_MASK(s);
            ed_b3(UA_ROUTE_N == 8u ? s != UAS_DRUMS : s == UAS_MAIN || s == UAS_DBUS || s >= UAS_RA, k & 127u, k >> 7);
        }
        return 1;
    }
    if (op == 1u) {
        if (na < 3u || a[2] > UAS_N || na < 3u + 2u * a[2])
            return 0;
        for (s = 0; s < a[2]; s++) {
            uint32_t k = a[3u + 2u * s] | (uint32_t)a[4u + 2u * s] << 7;
            if (k >> UA_ROUTE_N)
                return 0;                                 /* (a channel there is not) */
            m[s] = (uint8_t)k;
        }
        (void)ua_host_set(m, a[1] * 100u, fm1_ms);
    } else {
        rc = !ua_host_set(0, op == 2u ? a[1] * 100u : 0u, fm1_ms);
    }
    ed_b3(op, rc, ed_uamx_flags());
    return 1;
}
#define ED_UAMX_FN ed_uamx,
#define ED_UAMX_POLL() ua_host_poll(fm1_ms)
#else
#define ED_UAMX_FN
#define ED_UAMX_POLL() ((void)0)
#endif
