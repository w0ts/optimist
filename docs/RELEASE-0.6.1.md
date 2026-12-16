# Optimist 0.6.1

## New

- **SD card**: a card that offers High Speed runs in it. On our board a 32 GB card read 1.2 MB/s, with no errors in a minute of playing.
- **Builder items**: DEBUG STATS can be left out (4 KB of flash); USB TRACE shows what USB MIDI sent when it goes silent.

## Changed

- fm1-base's latest.
- Less flash, nothing removed: about 4 KB in mots-config.

## Fixed

- Bluetooth audio: fewer dropouts. It is sent at its true rate and follows the headphones' packet limit.
- TRS MIDI in: the song position comes through.
- Installing two builds one after the other no longer sends the FM-1 to update mode at the first start.

## Known

- The USB host code changed and has not been tried again with a Launchpad or a Digitone II. If yours stops working, go back to 0.6 and tell us.
- On a Mac, USB MIDI can go silent while the FM-1 plays on (seen twice in our tests, cause not found). Restarting the Mac's MIDI service brought it back.
- A click when the Launchpad switches between the FM-1 and the Digitone.

## Before installing

Same as 0.6: a package with a different memory layout than the one installed **erases** the projects in flash, autosave A and the FM6 voices. **Back up in the web editor first.**
