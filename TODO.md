# To do

Open work, most pressing first in each part. Done: delete the line (git keeps it).

## Wi-Fi and JANK

- [ ] **JANK with the Wi-Fi list open: test on an FM-1.** Open the Wi-Fi list, then switch JANK on: it should sync within
      seconds. Then stay on the JANK page: no scan there. (On `main`, host-tested only.)
- [ ] **JANK beside a joined router**, a tempo change on the jank, and JANK while playing: not tested with that fix.
- [ ] **High traffic: drop other networks' frames.** On a busy channel the neighbours' broadcasts fill the radio's queue.
      The fix is ready but not on `main`: fm1-base `topic/wifi-busy-network`. It needs a 1-minute A/B test at work,
      then a PR to fm1-base.
- [ ] **No address for minutes at a Freebox** (its DHCP answer comes just after the 2 s we wait). Fixed on `main`
      (9 of 9 joins against 3 of 10). More testing, then a PR: fm1-base `topic/dhcp-late-ack`.
- [ ] **Wi-Fi remote refused some presses.** Fixed on `main`; PR fm1-base#147 waits for its merge.
- [ ] **The screen mirror sends no picture after an install** until HOME is pressed. Probably the "Missing" popup: to check.

## USB

- [ ] **USB MIDI goes silent on one FM-1** while USB audio goes on; off and on clears it. Seen on several builds, cause not
      known. Next: install the build with the USB trace on that unit and wait for it.
- [ ] **A click when switching the cue** between units on the USB host: the source is not known.
- [ ] **A drive and a MIDI device on the same hub:** waits for the answer on felucca-bsp#56.

## SD card

- [ ] **exFAT: test on an FM-1**, with a card that holds nothing important (`SD_EXFAT`, host-tested only).
- [ ] **Offer the two exFAT power-cut fixes to fm1-base** (`topic/sd-exfat`), after that test.

## Release 0.7

- [ ] The JANK test above.
- [ ] Decide whether exFAT goes into 0.7; add it and the JANK fix to `docs/RELEASE-0.7.md`.
- [ ] Measure all costs again (`make costs-all`), every profile must fit.
- [ ] One full test run on `main`, then push: fm1-base first, then Optimist.
- [ ] Green GitHub build, tag, check the draft, publish; then tell Fades.
- [ ] `sd-card-mots`: 8-channel USB audio fails the classic build's checks. Decide before that profile is committed with it.
