# Optimist 0.6.2

## New

- **Samples in `/Samples`** at the card's root. An old card's `Optimist/Samples` is moved there; projects stay valid.
- **`make sdcard`** also puts Julius's m-apps on the card.
- **m-bootloader 3.1**: the builder, `make flash` and the install page update an older one when asked.

## Changed

- The compiler is pi32v2-llvm 23.1.8-1: about 4 KB less flash, a little faster.
- fm1-base's latest.

## Fixed

- A save no longer risks disturbing the second core while it works (fm1-base's flash gate).
- The SD card is fully started before the screen.
- USE while the card is being indexed waits for it, no NOT A SAMPLE.
- The builder's screen clock setting works again; 60 MHz is the default.

## Known

- The USB host code has not been tried again with a Launchpad or a Digitone II since 0.6. If yours stops working, go back to 0.6 and tell us.
- A click when the Launchpad switches between the FM-1 and the Digitone.
- On a Mac, USB MIDI can go silent while the FM-1 plays on (cause not found). Restarting the Mac's MIDI service brings it back.

## Before installing

Same as 0.6: a package with a different memory layout than the one installed **erases** the projects in flash, autosave A and the FM6 voices. **Back up in the web editor first.**
