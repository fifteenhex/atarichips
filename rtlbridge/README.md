# rtlbridge

The atarichips models, verilated, as one static library with a C header
per model, so an emulator can call them in place of its own.

```
make            build/libatarichips.a
make check      the library's own smoke tests (test_*.c)
```

| Header                   | Model(s)                                            | Notes                                                                                                          |
| ------------------------ | --------------------------------------------------- | -------------------------------------------------------------------------------------------------------------- |
| `atarichips_ttvideo.h`   | `tt_video`: TTVIDEO with the MCU's video counter    | one call = one dot; registers by 68030 address; XRGB8888 frames                                                |
| `atarichips_videl.h`     | `videl`: the Falcon030's VIDEL                      | one call = one master clock; registers by 68030 address; XRGB8888 frames, the underrun flag; VBL/HBL callbacks |
| `atarichips_falconsnd.h` | `falcon_sdma`: the Falcon030's sound DMA and matrix | one call = one host clock (the rate bases derived from it); DMA and DAC through callbacks; SNDINT/SOUNDINT     |

Each model is a fragment, `<model>.mk`, appending to `MODELS`, `SHIMS`
and `TESTS` (the Makefile's header), the layout of retrochips' bridge.
Link with `-lstdc++ -lpthread -lm`. The tests check the LIBRARY, not
the chip, which is `tb/`'s business.

## Cost

Measured by `test_*.c` on the development VM at a load average of
about 45 (other jobs sharing it), so an upper figure:

| Model        | Cost                                      | At the chip's own rate                                                                                       |
| ------------ | ----------------------------------------- | ------------------------------------------------------------------------------------------------------------ |
| TTVIDEO      | 89 ns per dot                             | 2.9 cores at 32.215905 MHz: run it a line or a frame at a time, as wanted                                    |
| VIDEL        | 179 ns per master clock (on epyc, shared) | 4.5 cores at 25.175 MHz                                                                                      |
| Falcon sound | 177 ns per clock (on epyc, shared)        | 2.8 cores at 16 MHz: it needs only the clocks around its rate bases and DMA, so a host can tick it in bursts |
