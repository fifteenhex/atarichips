# The Falcon030's sound chip: sound DMA and the connection matrix

`rtl/falcon_sdma/falcon_sdma.sv`, `tb/tb_falcon_sdma.cpp`,
`tb/mutants-falcon_sdma.sh`. Document keys: [falcon030.md](falcon030.md).

The chip Hatari calls the crossbar and the community the SDMA: two
sound DMA channels with a 32-byte FIFO each, the 4x4 matrix between the
sound sources and receivers, the codec's adder, ADC gain and DAC
attenuation, the sample-rate prescaler, and the DSP connector's three
general purpose bits. One model; the codec's converters are ideal.

## What the model does, and where that is said

| Behaviour                                                                                                                      | Source                                            |
| ------------------------------------------------------------------------------------------------------------------------------ | ------------------------------------------------- |
| four sources (DMA playback, DSP transmit, external input, ADC), four receivers (DMA record, DSP receive, external output, DAC) | HRG .20 (the drawing), .22                        |
| each receiver connected to one source; a source to any number of receivers                                                     | HRG .20                                           |
| the DAC fed through an adder of the ADC and the matrix; ADDERIN bit 0 the ADC, bit 1 the matrix                                | HRG .20 (the drawing), SND .3                     |
| every source picks its master clock: 25.175 MHz, 32 MHz or external                                                            | HRG .20-.21                                       |
| sample rate = clock / 256 / (prescale + 1); prescale 1-11; 0 the STE-compatible rates; 12 and up muted                         | SND .7, .10 (the table); HRG .21 (the arithmetic) |
| the STE-compatible rates come from the 25.175 MHz clock: 50, 25, 12.5 (and 6.25) kHz                                           | HRG .21                                           |
| eight 16-bit slots a sample period: up to four stereo tracks                                                                   | HRG .21                                           |
| playback 1-4 tracks, record 1-4, the DAC monitors one track                                                                    | SND .4, .5                                        |
| 8-bit stereo, 16-bit stereo, 8-bit mono                                                                                        | SND .4 setmode                                    |
| a 32-byte FIFO a DMA channel; record writes memory when its FIFO is half full                                                  | HRG .23-.24                                       |
| play or record once, or repeat; stopping record flushes its FIFO                                                               | SND .5 buffoper                                   |
| the frame-end interrupt from timer A or the MFP's I7, for play, record or both                                                 | SND .5 setinterrupt                               |
| ADC input per channel: microphone or the PSG                                                                                   | SND .3 ADCINPUT; HRG .32                          |
| gain +1.5 dB a step and attenuation -1.5 dB a step, four bits a channel                                                        | SND .2                                            |
| left/right overflow flags                                                                                                      | SND .8 sndstatus                                  |
| the DSP connector's three GPIO bits: direction and data, reads the pins                                                        | SND .6, HRG .27                                   |

## The registers ($FF8900-$FF8943): Hatari's reading, UNVERIFIED

| Address      | Bits                                                                             |
| ------------ | -------------------------------------------------------------------------------- |
| $8900        | 3: record -> timer A, 2: play -> timer A, 1: record -> I7, 0: play -> I7         |
| $8901        | 7: select record registers, 5: record repeat, 4: record, 1: play repeat, 0: play |
| $8903/05/07  | frame start (selected channel), low bit 0                                        |
| $8909/0B/0D  | frame count: the selected channel's pointer                                      |
| $890F/11/13  | frame end, low bit 0                                                             |
| $8920        | 5:4 the monitored track, 1:0 play tracks - 1                                     |
| $8921        | 7: mono, 6: 16 bits, 1:0 the STE rate                                            |
| $8922, $8924 | microwire: data reads 0; the mask reads inverted, then restored                  |
| $8930        | source controller: four bits a source, clock in bits 2:1 of each                 |
| $8932        | destination controller: four bits a receiver, source in bits 2:1                 |
| $8934, $8935 | external divider (stored); internal prescale (3:0)                               |
| $8936, $8937 | record tracks - 1; ADDERIN                                                       |
| $8938, $8939 | ADC input (1: left, 0: right; 1 = PSG); gain LLLLRRRR                            |
| $893A        | attenuation XXXXLLLL RRRRXXXX                                                    |
| $893C        | codec status (5: left overflow, 4: right)                                        |
| $8940, $8942 | GPIO direction, data                                                             |

The source numbering of the controllers (0 DMA playback, 1 DSP, 2
external, 3 ADC) is SND .7's devconnect numbering; that each four-bit
field carries it in bits 2:1 is Hatari's.

## Unverified facts

* Every address and bit position above (Hatari's).
* SNDINT and SOUNDINT are low while a selected channel runs and high
  when it stops; at a repeating frame's end they go high briefly
  (15 clocks here). Hatari measured the polarity on a Falcon.
* The repeat bit is taken when a channel starts (Hatari, measured).
* A frame ends when the FETCH reaches the frame end; the FIFO then plays
  out. A repeating frame starts again with no gap.
* An empty playback FIFO at a sample strobe gives the receivers no frame
  (the last one is held).
* The STE-compatible base rate is 50.066 kHz (Hatari's figure) and in
  STE mode every source runs at it, whatever its clock bits.
* 8-bit samples are the top byte of the DAC's 16 bits (Hatari scales
  them by 64).
* The gain and attenuation are exact 1.5 dB steps from 0 dB (SND .2 gives
  the step, not the zero); the adder saturates.
* Record writes a word as soon as the FIFO holds one (HRG .23 says half
  full: the same bytes, at other moments).
* The codec status register resets to 0 (Hatari writes $2401).

## Gaps

* No DSP: its transmit source is silent, its receive a sink, the
  tristate bits stored.
* Nothing on the external port: a source on the external clock never
  ticks; the external divider is stored only.
* Handshake mode behaves as continuous mode.
* The microphone input is a port (zero in smol68k's machine).
* Hatari's "special transfer" (DMA play to DSP receive at 32 MHz shifts
  two bits) is not modelled.
* The bus cycle: the DMA ports are request/acknowledge, longword reads
  for playback, word writes for record.
* No pin table. The C bridge is `rtlbridge/atarichips_falconsnd.h`.

## Gates

`make check-falcon_sdma`: 66 checks. `make mutants-falcon_sdma`: every
mutant caught (the count is in the README's state table).
