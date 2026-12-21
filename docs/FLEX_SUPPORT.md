# FlexRadio support

Started 13 December 2026. Our own code. The protocol facts were gathered from the notes and behaviour of the
AetherSDR project (GPL-3.0, https://github.com/aethersdr/AetherSDR); none of its code is used.

No Flex radio is available to the developer, so **nothing here is confirmed until a tester says so**.

## Stages

1. Protocol text: discovery, commands, replies (`hl2::flex`, done, tested with made-up data only).
2. A "Flex check" a tester can run: find the radio, connect, record what it says to a file they can send back.
3. Receive: frequency and mode, spectrum, audio.
4. Transmit, only after receive is confirmed on a real radio.

## To confirm on a real radio

- Discovery broadcasts on UDP 4992: whether there is a binary header (the parser copes with either).
- Command channel on TCP 4992, lines ending in LF.
- The keepalive or ping the radio expects.
- Which models and firmware work (the reference supports firmware 4.x, not 3.x).
