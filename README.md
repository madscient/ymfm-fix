# ymfm

> **This is an unofficial fork of [ymfm](https://github.com/aaronsgiles/ymfm).**
> It follows the upstream `main` branch and adds fixes where ymfm differs from the real chips.
> Each fix is also offered upstream as a pull request.
> Please report problems with ymfm itself [upstream](https://github.com/aaronsgiles/ymfm/issues).
>
> Differences from upstream:
>
> * YM2414 (OPZ): FINE is added to the multiple and to the fixed frequency instead of being ORed in ([#81](https://github.com/aaronsgiles/ymfm/issues/81)), and fixed frequency mode plays at the programmed frequency (upstream plays it about 1024 times too low). In ratio mode only 20 bits of FINE × frequency are kept, so a large FINE at the top of the range wraps and plays low. These follow the phase generator of [YM2414-LLE](https://github.com/nukeykt/YM2414-LLE); the wrap was checked on a real YM2414. Offered upstream as pull request [#90](https://github.com/aaronsgiles/ymfm/pull/90).
> * YM2414 (OPZ): a key on starts the attack from 60 dB unless the attack rate is 63, so a re-key during the release drops about 40 dB, as on the real chip; only rate 63 reaches 0 dB at once ([#80](https://github.com/aaronsgiles/ymfm/issues/80) item 3). This follows the envelope generator of YM2414-LLE; the drop at a re-key was checked on a real YM2414. Offered upstream as pull request [#91](https://github.com/aaronsgiles/ymfm/pull/91).
> * YM2414 (OPZ): bit 7 of $20-$27 sends a channel to one of the two outputs (output 1 when set, as on the YM2151), and the channel goes to both only while bit 2 of $0A and bit 0 of $30-$37 are set; while bit 2 of $0A is clear, bits 1-0 of $30-$37 move the key code by +1, -2 or -1 semitones; these bits are only taken while bit 0 of $15 is set ([#80](https://github.com/aaronsgiles/ymfm/issues/80) items 1 and 2). Upstream sends every channel to both outputs by default; here a channel without bit 7 goes to output 0 only, as on the chip. These follow YM2414-LLE; the output selection and the +1 semitone were checked on a real YM2414. Offered upstream as pull request [#93](https://github.com/aaronsgiles/ymfm/pull/93).
> * YM2414 (OPZ): $08 keys the operators on and off as on the YM2151 ([#20](https://github.com/aaronsgiles/ymfm/issues/20)), and a $08 write no longer restores $E0-$FF from a preset memory ([#54](https://github.com/aaronsgiles/ymfm/issues/54)). Bit 6 of $20-$27 does not key on; it enables an envelope interrupt: while the envelope of the watched operator of an enabled channel is at 60 dB of attenuation or more, status bit 5 is set and the IRQ line goes active, until a $14 write with bit 6 set. These follow YM2414-LLE; the key on with $08 was checked on a real YM2414, the interrupt was not. The TX81Z firmware works this way: it keys a channel off with $08, enables this interrupt, and keys the channel on with $08 from its interrupt handler, which reads the channel from bits 4-2 of the status; bit 6 of the status for operator 2 is inferred. With this change the TX81Z firmware plays in MAME, each note keyed on from the interrupt handler. Offered upstream as pull request [#94](https://github.com/aaronsgiles/ymfm/pull/94).
> * OPN family (SSG-EG): the output inversion follows the mode register every sample, so a mode written while a note plays takes effect at once ([#50](https://github.com/aaronsgiles/ymfm/issues/50)), and hold modes 3 and 5 keep the level where the decay stopped instead of setting it to the midpoint, so some inverted holds end silent ([#49](https://github.com/aaronsgiles/ymfm/issues/49)). This follows [Nuked-OPN2](https://github.com/nukeykt/Nuked-OPN2); both were checked on a real YM2608. Offered upstream as pull request [#92](https://github.com/aaronsgiles/ymfm/pull/92).
> * YMF278B (OPL4), envelope of the wavetable part: it clocks every other sample, as the comment in the code describes; upstream clocks it on every sample, so attacks, decays and releases run twice as fast. DAMP decays slowly down to -12 dB from every state and stops an attack at its level; upstream only takes the slow part from the decay phase. The pseudo-reverb decays at 16 dB/s; upstream takes about 8 times as long. The decay rates, an attack rate, DAMP and the pseudo-reverb were checked on a real YMF278B. Offered upstream as pull request [#98](https://github.com/aaronsgiles/ymfm/pull/98).
> * YMF278B (OPL4), LFO of the wavetable part: vibrato moves the F-number by the amounts measured on a real YMF278B, the same in every octave; upstream's swing halves with each octave up and is under 2 cents at octave 0. The LFO reset bit stops vibrato and tremolo for as long as it is set, as on the chip; upstream only looks at it at a key on. Offered upstream as pull request [#99](https://github.com/aaronsgiles/ymfm/pull/99).
> * YM2151 (OPM), YM2164 (OPP) and YM2414 (OPZ): the key code that selects the DT1 detune and the key scaling of the envelope is taken after DT2 is added, so the envelope of a note that uses DT2 can run faster; upstream takes it before. The decay and the DT1 detune were checked on a real YM2151, YM2164 and YM2414. Offered upstream as pull requests [#101](https://github.com/aaronsgiles/ymfm/pull/101) (YM2151, YM2164) and [#102](https://github.com/aaronsgiles/ymfm/pull/102) (YM2414).
> * All FM chips except the YM3806, YM3533 and YMF271: a bit of the test register holds the phase of every operator in reset (bit 3 of $21 on the OPN family, of $01 on the YM2151, and of $09 on the YM2164 and YM2414; bit 2 of $01 on the OPL family and of $0F on the OPLL family). While it is set the sound stops, and when it is cleared every operator starts again from phase 0; the envelopes keep running. Upstream ignores the bit. Checked on a real YM2608, YM2151, YM2164, YM2414, Y8950, YM3812, YMF278B and YM2413; on a real YMF262, only that the sound stops. The YM2203, YM2610, YM2612, YM3438 and YMF276, and the restart on the YMF262, follow LLE cores; the rest (YM3526, YMF288, YMF289B, YM2423, YMF281 and DS1001) are assumed to work like the others of their family. Offered upstream as pull request [#103](https://github.com/aaronsgiles/ymfm/pull/103).
> * YM2164 (OPP): upstream plays it as a YM2151. Here a total level written with bit 7 set is reached gradually, at the speed set in $00-$07; the test register is at $09 instead of $01, and its bit 4 fills $00-$07 and $20-$FF with $FF; timer B runs at half the speed. These were checked on a real YM2164, except for timer B and bit 1 of the test register (LFO reset), which follow [Nuked-OPM](https://github.com/nukeykt/Nuked-OPM). States saved by `ym2164` before this change do not load. Offered upstream as pull request [#104](https://github.com/aaronsgiles/ymfm/pull/104).
> * CSM mode (OPM, OPN and OPL families): a key on by timer A (timer 1 on the OPL family) lasts one sample, as in [Nuked-OPN2](https://github.com/nukeykt/Nuked-OPN2), [Nuked-OPM](https://github.com/nukeykt/Nuked-OPM) and [Nuked-OPL2-Lite](https://github.com/nukeykt/Nuked-OPL2-Lite); upstream keeps it on until the next register write or for up to 4096 samples, and the overflows in between do not key on again ([#100](https://github.com/aaronsgiles/ymfm/issues/100)). This is the change of pull request [#97](https://github.com/aaronsgiles/ymfm/pull/97) by Takayoshi Kochi. It was compared with these cores; on a real YM2151 and YM2608 the key on is shorter than two samples, which agrees.
> * CSM mode (OPM, OPN and OPL families): starting timer A (timer 1 on the OPL family) with the CSM bit set keys on as an overflow does; upstream stays silent until the first overflow. On the OPN and OPL families the envelope does not move on the sample of a CSM key on, so only an attack rate that reaches full volume at once can be heard; upstream plays slower attacks as well. The start was checked on a real YM2151, YM2608 and YM3812, and the silence of slower attacks on a real YM2608 and YM3812. A real YM2151 does sound with slower attacks, as in upstream, so the OPM keeps that. Not offered upstream yet, as it builds on pull request [#97](https://github.com/aaronsgiles/ymfm/pull/97).
> * YM2414 (OPZ): no CSM mode; upstream takes bit 7 of $14 as on the YM2151 and keys all channels on at every overflow of timer A. A real YM2414 stays silent there, while a real YM2151 sounds. Offered upstream as pull request [#105](https://github.com/aaronsgiles/ymfm/pull/105).
> * YM2414 (OPZ), release: while bit 0 of $15 is set, a release rate of 0 is played as 11; upstream hardly lets such a note fade. The reverb rates start for all four operators of a channel once operator 4 is down to -12 dB, or -18 dB with bit 3 of its $C0-$DF register (bit 5 set), also while the key is held, stay in use until the next key on (counted separately for operators 1 and 2 and for operators 3 and 4), and are off while bit 0 of $15 is clear; upstream switches each operator on its own at -18 dB, and only after the key off. Checked on a real YM2414, with operators 1, 2 and 4; operator 3 follows YM2414-LLE. Offered upstream as pull request [#106](https://github.com/aaronsgiles/ymfm/pull/106).
> * YM2414 (OPZ): a total level written with bit 7 set moves to its new value by 1/8 of a unit every N + 1 samples, N being register $00-$07 of the channel; upstream applies it at once. Unlike on the YM2164, it stops on the target from both sides. Checked on operator 4 of a real YM2414; the rest follows YM2414-LLE. States saved by `ym2414` before this change do not load. Offered upstream as pull request [#107](https://github.com/aaronsgiles/ymfm/pull/107).
> * YM2413 (OPLL) and its relatives: the phase of both operators of a channel is reset when the carrier starts its attack; upstream resets each one at the start of its own attack, which changes the timbre of a note that follows another one. Checked on a real YM2413. In rhythm mode the operators of channels 7 and 8 reset their own phase, as in [Nuked-OPLL](https://github.com/nukeykt/Nuked-OPLL). Offered upstream as pull request [#108](https://github.com/aaronsgiles/ymfm/pull/108).
> * YM2420 (OPLL2): added as `ym2420`, a YM2413 whose block and F-number are laid out differently in $10-$18 and $20-$28. The layout is the one published for the chip, and the one in [Nuked-OPLL](https://github.com/nukeykt/Nuked-OPLL) and [emu2413](https://github.com/digital-sound-antiques/emu2413); everything else is taken to be the same as on the YM2413. A real YM2420 and a real YM2413 playing the same test song agree on that: only the layout differed. Offered upstream as pull request [#109](https://github.com/aaronsgiles/ymfm/pull/109).
> * YM2413 (OPLL) and its relatives: the addresses $19-$1F, $29-$2F and $39-$3F, which have no channel of their own, reach channels 1-7; upstream ignores them. Checked on a real YM2413 and YM2420. Offered upstream as pull request [#110](https://github.com/aaronsgiles/ymfm/pull/110).
> * YM2413 (OPLL) and its relatives, test register ($0F): bit 0 plays every sounding operator at full volume, past the envelope, the volume and the tremolo. Bit 1 holds the tremolo and the vibrato at their start and the noise at 1, so the hi-hat and the snare lose their noise. Bit 3 runs the tremolo and the vibrato 64 and 1024 times as fast, the tremolo as a sawtooth, and stops all but the fastest envelope rates; which ones depends on bit 2 of the last byte written. Upstream ignores the register. Checked on a real YM2413, except for the attack rates and the decay rates above 51 under bit 3, which follow [Nuked-OPLL](https://github.com/nukeykt/Nuked-OPLL). Not offered upstream yet.
> * OPL family, test register ($01): bit 0 plays every operator at full volume, past the envelope, the volume and the tremolo; on the YM3526, Y8950 and YM3812 a channel that has died away stays silent, from the YMF262 on it plays too. Bit 7 (bit 1 from the YMF262 on) holds the tremolo and the vibrato at their start and the noise at 1. Bit 3 (bit 4 from the YMF262 on) runs the tremolo and the vibrato 64 and 1024 times as fast; bit 4 from the YMF262 on also returns every envelope to full volume. Upstream ignores these bits. Checked on a real Y8950, YM3812 and YMF262, except for the noise and the drums, which follow [YM3812-LLE](https://github.com/nukeykt/YM3812-LLE) and [YMF262-LLE](https://github.com/nukeykt/YMF262-LLE); the YM3526, YMF278B and YMF289B are assumed to work like the others. Not offered upstream yet.
> * OPL and OPLL families, vibrato: the fraction of what the vibrato adds to the F-number is dropped, so some notes have less vibrato, and a note with an F-number of 128-255 has none while bit 6 of $BD is clear; upstream keeps the fraction. When the sum exceeds 10 bits the pitch rises as it should; upstream drops it to almost 0 Hz. Checked on a real Y8950, YM3812, YMF262 and YM2413. Offered upstream as pull request [#111](https://github.com/aaronsgiles/ymfm/pull/111).
> * OPL and OPLL families, lowest octave: the lowest bit of the F-number has no effect in octave 0, nor in octave 1 with a multiple of 0.5 on the OPL family, so a note there can be up to one F-number step lower than upstream plays it. Checked on a real Y8950, YM3812, YMF262 and YM2413. Offered upstream as pull request [#112](https://github.com/aaronsgiles/ymfm/pull/112).
> * OPL and OPLL families, rhythm mode: the hi-hat and the top cymbal jump between their two phases on `(h2 ^ h7) | (h3 ^ t5) | (t3 ^ t5)`, h being the phase of the operator of the hi-hat, t that of the cymbal, and h2 bit 2 of h; upstream has `h3` alone in the middle. On the OPLL family h comes from the hi-hat; upstream takes it from the bass drum, whose pitch then changes the sound of both. From the YMF262 on the cymbal plays at the phases 0x80 and 0x280, which makes it 3 dB quieter with a sine; upstream uses 0x100 and 0x300, as on the older chips. Checked on a real Y8950, YM3812, YMF262 and YM2413. Offered upstream as pull request [#113](https://github.com/aaronsgiles/ymfm/pull/113).
> * YMF289B: `output_data` holds two values, matching `OUTPUTS` ([#69](https://github.com/aaronsgiles/ymfm/pull/69)).
> * YM2608 and Y8950: `adpcm_b_rom_ram()` returns the ROM/RAM bit of the ADPCM-B memory, so a host can tell ROM accesses from RAM accesses inside `ymfm_external_read()` and `ymfm_external_write()`, where both come as `ACCESS_ADPCM_B` ([#76](https://github.com/aaronsgiles/ymfm/issues/76) item 1). Offered upstream as pull request [#95](https://github.com/aaronsgiles/ymfm/pull/95).
> * Y8950: bit 1 of $08 selects 64Kbit DRAM and no longer switches the ADPCM-B memory to 8-bit DRAM addressing (32-byte units); with the bit set, the host gets the addresses a 64Kbit DRAM sees, without RAS A8 and CAS A8, as measured on a real Y8950 ([#76](https://github.com/aaronsgiles/ymfm/issues/76) item 2). Offered upstream as pull request [#95](https://github.com/aaronsgiles/ymfm/pull/95).

<div style='text-align:center;margin:auto'>
<img src='https://aarongiles.com/img/icon-ymfm.png' width='128px'>
</div>

[ymfm](https://github.com/aaronsgiles/ymfm) is a collection of BSD-licensed Yamaha FM sound cores (OPM, OPN, OPL, and others), written by [Aaron Giles](https://aarongiles.com)

## Supported environments

This code should compile cleanly in any environment that has C++14 support.
It has been tested on gcc, clang, and Microsoft Visual C++ 2019.

## Supported chip families

Currently, support is present for the following chips (organized by header file):

* ymfm_misc.h:
	* YM2149 (SSG) [1983: MSX; Atari ST]
* ymfm_opm.h:
	* YM2151 (OPM) [1983: Sharp X1, X68000; MSX; synths: DX21, DX27, DX100]
	* YM2164 (OPP) [1985: FB-01 MIDI Expander; IBM Music Feature Card; MSX; synths: Korg DS-8, 707]
* ymfm_opn.h:
	* YM2203 (OPN) [1984: NEC PC-88, PC-98, NEC PC-6001mkII SR, PC-6601 SR]
	* YM2608 (OPNA) [1985: NEC PC-88, PC-98]
	* YM2610 (OPNB) [1987: Neo Geo]
	* YM2610B (OPNB2)
	* YM2612 (OPN2) [1988: Sega Mega Drive/Genesis; FM Towns]
	* YM3438 (OPN2C)
	* YMF276 (OPN2L)
	* YMF288 (OPN3L) [1995: NEC PC-98]
* ymfm_opl.h:
	* YM3526 (OPL) [1984: C64 SFX Sound Expander]
	* Y8950 (MSX-Audio) [1984: MSX]
	* YM3812 (OPL2) [1985: AdLib, Sound Blaster; synths: some Portasound keyboards]
	* YMF262 (OPL3) [1988: Sound Blaster Pro 2.0, SB16]
	* YMF289B (OPL3L)
	* YMF278B (OPL4) [1993: MSX Moonsound cartridge]
	* YM2413 (OPLL) [1986: Sega Master System, Mark III; MSX; synths: Portasound PSS-140, PSS-170, PSS-270]
	* YM2423 (OPLL-X)
	* YMF281 (OPLLP)
	* DS1001 (Konami 053982/VRC7) [1991: Famicom cartridge Lagrange Point]
* ymfm_opq.h:
	* YM3806 (OPQ) [synths: PSR-60/70]
* ymfm_opz.h:
	* YM2414 (OPZ) [1987: synths: TX81Z, DX11, YS200; Korg Z3 guitar synth]

There are some obviously-related chips that also are on my horizon but have no implementation as yet:

* YMW-258-F 'GEW8' (aka Sega 315-5560 aka Sega Multi-PCM)
* YMF271 (OPX)
* YM21280 (OPS) / YM21290 (EGS) [synths: DX7, DX1, DX5, DX9, TX7, TX216, TX416, TX816]
* OPK?

## History

These cores were originally written during the summer and fall of 2020 as part of the [MAME](https://mamedev.org/) project.
As such, their design started off heavily based on how MAME works.

The OPM/OPN cores first appeared in MAME 0.230.
The OPL cores were added in MAME 0.231.
A further rewrite to abstract MAME dependencies is planned for MAME 0.232.

The goal was threefold:
1. provide BSD-licensed emulation cores that are more compatible with MAME's core licensing
1. modernize and unify the code around a common implementation of shared features
1. improve accuracy where possible based on discoveries made by others

## Accuracy

The goal of these cores is not 100% digital accuracy.
To achieve that would require full emulation of the pipelines, which would make the code extremely difficult to comprehend.
It would also make it much harder to share common implementations of features, or to add support for less well-known chip types.
If you want that level of accuracy, there are [several](https://github.com/nukeykt/Nuked-OPN2) [decap-based](https://github.com/nukeykt/Nuked-OPM) [emulation cores](https://github.com/nukeykt/Nuked-OPLL) out there.

Instead, the main goals are:
1. Extremely high (audibly indistinguishable) accuracy
1. Reasonable performance
1. Clean design with readable code
1. Clear documentation of the various chips

## General approach

Check out the [examples directory](https://github.com/aaronsgiles/ymfm/tree/main/examples) for some example usage patterns.
I'm not a big fan of makefiles for simple things, so instructions on how to compile each example are provided at the top.

# IMPORTANT

As of May 2021, the interface to these is still a bit in flux.
Be prepared when syncing with upstream to make some adjustments.

### Clocking

The general philosophy of the emulators provided here is that they are clock-independent.
Much like the actual chips, you (the consumer) control the clock; the chips themselves have no idea what time it is.
They just tick forward each time you ask them to.

The way you move things along is via the `generate()` function, which ticks the internal system forward one or more samples, and writes out an array out chip-specific `output_data`.
But what, exactly, is a "sample", and how long is it?

This is where the external clock comes in.
Most of the Yamaha chips are externally clocked in the MHz range.
They then divide that clock by a factor (sometimes dynamically controllable), and then the internal operators are pipelined to further divide the clock.

For example, the YM2151 internally divides the clock by 2, and has 32 operators to iterate through.
Thus, for a nominal input lock of 3.58MHz, you end up at around a 55.9kHz sample rate.
Fortunately, all the chip implementations can compute this for you; just pass the raw external clock value to the `sample_rate()` method and it will hand you back the output sample rate you want.

Then call `generate()` that many times per second to output the results.

But what if I want to output at a "normal" rate, like 44.1kHz?
Sorry, you'll have to rate convert as needed.

### Reading and Writing

To read or write to the chips, you can call the `read()` and `write()` methods.
The offset provided corresponds to the addressing input lines in a (hopefully) logical way.

For reads, almost all chips have a status register, which you can read via `read_status()`.
Some chips have a data port that can be read via `read_data()`.
And chips with extended addressing may also have `read_status_hi()` and `read_data_hi()`.

For writes, almost all chips have an address register and a data register, and so you can reliably count on there being a `write_address()` and `write_data()` method as well.
If the chip supports extended addressing, it may also have `write_address_hi()` and `write_data_hi()`.

