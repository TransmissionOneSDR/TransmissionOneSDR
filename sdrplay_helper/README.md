# t1-sdrplay-helper

A small stand-alone program (MIT licence) that reads an SDRplay RSP receiver through SDRplay's own API and passes the samples to
whatever started it. Transmission One SDR uses it; any other program can. It contains no code from Transmission One SDR.

The user installs SDRplay's "Hardware API" (3.15 or a later 3.x) from sdrplay.com. Nothing of SDRplay's is shipped here.

## Command line

    t1-sdrplay-helper [--mode narrow|dab|adsb] [--gain 20..59] [--lna 0..9] [--antenna 0..2] [--bias 0|1] [--ppm n]

Modes: narrow = 192 kS/s, dab = 2.048 MS/s, adsb = 2.0 MS/s. `--antenna` is for the RSP2 (0 = A, 1 = B, 2 = Hi-Z).

## Commands (text lines on standard input)

    freq <hz>      tune
  wide 0|1       the wide view off or on (narrow mode): samples at 6.144 MS/s and sends Wide messages with 5 MHz of spectrum
    atten <db>     extra gain reduction
    start          start samples
    stop           stop samples
    quit           close the receiver and exit (closing the input does the same)

## Replies (binary messages on standard output)

Each message: 4-byte type, 4-byte payload length (both little endian), payload.

| Type | Meaning | Payload |
|---|---|---|
| 1 | Ready: the receiver is open | protocol version as text ("1") |
| 2 | Error | text for the user |
| 3 | Started | none |
| 4 | Stopped: no more samples follow | none |
| 5 | Samples | signed 16-bit I, Q pairs |
| 6 | Overload | 1 byte: 1 = detected, 0 = cleared |
