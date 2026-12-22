# rtlbridge

The atarichips models, verilated, as one static library with a C header
per model, so an emulator can call them in place of its own.

```
make            build/libatarichips.a
make check      the library's own smoke tests (test_*.c)
```

| Header                 | Model(s)                                         | Notes                                                           |
| ---------------------- | ------------------------------------------------ | --------------------------------------------------------------- |
| `atarichips_ttvideo.h` | `tt_video`: TTVIDEO with the MCU's video counter | one call = one dot; registers by 68030 address; XRGB8888 frames |

Each model is a fragment, `<model>.mk`, appending to `MODELS`, `SHIMS`
and `TESTS` (the Makefile's header), the layout of retrochips' bridge.
Link with `-lstdc++ -lpthread -lm`. The tests check the LIBRARY, not
the chip, which is `tb/`'s business.

## Cost

Measured by `test_*.c` on the development VM at a load average of
about 45 (other jobs sharing it), so an upper figure:

| Model   | Cost          | At the chip's own rate                                                    |
| ------- | ------------- | ------------------------------------------------------------------------- |
| TTVIDEO | 89 ns per dot | 2.9 cores at 32.215905 MHz: run it a line or a frame at a time, as wanted |
