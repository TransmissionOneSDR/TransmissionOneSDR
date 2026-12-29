# t1-rtlsdr-helper and t1-rx888-helper

Small programs that run an RTL-SDR dongle or an RX-888 and pass the samples to Transmission One SDR. Each is an optional part of the
installer (on Linux the package includes both). They are built from this project's own receiver code (`src/hl2/rtlsdr`, `src/hl2/rx888`) and carry its licence.

The RTL-SDR helper loads `rtlsdr.dll` (not supplied) from its own folder, or the file chosen in Settings. The RX-888 helper needs the
firmware file `SDDC_FX3.img` (not supplied).

## Command line

    t1-rtlsdr-helper [--gain tenths-of-dB] [--ppm n] [--bias 0|1] [--library rtlsdr.dll]
    t1-rx888-helper  [--vga 0..255] [--rate adc-hz] [--firmware SDDC_FX3.img]

## Commands (text lines on standard input)

    freq <hz> [receiver]   tune; receiver 0 or 1 (RX-888 only has a second one)
    atten <db>             less gain
    start <1|2>            start samples for that many receivers
    stop                   stop samples
    quit                   close the receiver and exit (closing the input does the same)

## Replies

As `sdrplay_helper/README.md`, except that samples are type 7: 32-bit float I, Q pairs at 192 kS/s, all of the first receiver's
block followed by all of the second's. Ready from the RX-888 helper is "1 <firmware version>".
