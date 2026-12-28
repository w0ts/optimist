# To do

Open work, most pressing first in each part. Done: delete the line (git keeps it).

## Wi-Fi and JANK

- [ ] **Wi-Fi went deaf after a frame longer than 1,024 B** (JANK did not sync with the Wi-Fi list open). Fixed on `main`:
      on the FM-1 that failed 8 of 8, 1 of 6 before. After the test below, a PR: fm1-base `topic/wifi-large-frames`
      (upstream `main` has the same fault).
- [ ] **A scan left the wrong receive filter in** for JANK. Fixed on `main`; fm1-base `topic/wifi-scan-filter`.
- [ ] **Test the Wi-Fi and JANK fixes in detail**, on both FM-1s with the same build (so far: short tries, no router
      joined): Wi-Fi list open, then JANK on, many tries; beside a joined router; a tempo change on the jank and on the
      other FM-1; while playing, with the SD card and USB audio in use; an hour or more; a busy place (work); joining a
      network and the Wi-Fi remote still work; the 3 KB of RAM.
- [ ] **High traffic: drop other networks' frames.** On a busy channel the neighbours' broadcasts fill the radio's queue.
      Fixed on `main`; fm1-base `topic/wifi-busy-network`. It still needs a 1-minute A/B test at work, then a PR.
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
