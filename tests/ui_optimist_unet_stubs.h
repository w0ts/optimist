/* SPDX-License-Identifier: GPL-3.0-only */
/* tests/ui_optimist_test.c with -DUNET_TEST: the release's USB network under the UI (fm1-base's ui/opt_unet.h, the REAL file, over
 * stand-ins for fm1-base's plat_usb_net_* and plat_wifi_get_mode: what the computer's adapter is doing is the test's to set).
 * Included before ui/optimist/optimist.c (OPT_HAS_UNET makes UNET_UI, SYSTEM > USB ETH) and before storage/settings_word.c
 * (the old NETWORK's bit 31). tests/ui_optimist_unet.h is the test. */
#ifdef UNET_TEST
#define FM1B_USB_NET 1
enum { USB_NET_NONE = 0, USB_NET_OFF = 1, USB_NET_WAIT = 2, USB_NET_UP = 3 };
enum { WIFI_MODE_OFF, WIFI_MODE_AUTO, WIFI_MODE_MAN, WIFI_MODE_AP, WIFI_MODE_AP_MAN, WIFI_MODE_JANK, WIFI_MODE_JANK_HOST, WIFI_MODE_JANK_AUTO };
static int ue_sw, ue_presented, ue_ready, ue_wifi_mode, ue_sets, ue_pres_calls;     /* the switch as kept, the adapter presented, the computer's link, WI-FI's mode */
static uint32_t ue_addr, ue_wifi_addr;
int plat_usb_net_on(void) { return ue_sw; }
void plat_usb_net_set(int on) { ue_sw = on != 0; ue_presented = ue_sw; ue_sets++; }
void plat_usb_net_present(int on) { ue_presented = on != 0; ue_pres_calls++; }
int plat_usb_net(void) { return !ue_presented ? USB_NET_OFF : ue_ready ? USB_NET_UP : USB_NET_WAIT; }
uint32_t plat_usb_net_addr(void) { return ue_ready && ue_presented && (ue_wifi_mode == WIFI_MODE_OFF || ue_wifi_mode == WIFI_MODE_JANK_AUTO || ue_wifi_addr) ? ue_addr : 0u; }
uint32_t plat_wifi_addr(void) { return ue_wifi_addr; }
int plat_wifi_get_mode(void) { return ue_wifi_mode; }
#include "../fm1base/optimist/ui/opt_unet.h"
#endif
