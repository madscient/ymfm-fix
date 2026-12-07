# ymfm

> **This is an unofficial fork of [ymfm](https://github.com/aaronsgiles/ymfm).**
> It follows the upstream `main` branch and adds fixes where ymfm differs from the real chips.
> Each fix is also offered upstream as a pull request.
> Please report problems with ymfm itself [upstream](https://github.com/aaronsgiles/ymfm/issues).
>
> Differences from upstream:
>
> * Includes upstream pull request [#82](https://github.com/aaronsgiles/ymfm/pull/82) (YM2612 data writes go to the bank chosen by the address write), not yet merged upstream.
> * YM2414 (OPZ): FINE is added to the multiple and to the fixed frequency instead of being ORed in ([#81](https://github.com/aaronsgiles/ymfm/issues/81)), and fixed frequency mode plays at the programmed frequency (upstream plays it about 1024 times too low). In ratio mode only 20 bits of FINE × frequency are kept, so a large FINE at the top of the range wraps and plays low. These follow the phase generator of [YM2414-LLE](https://github.com/nukeykt/YM2414-LLE); the wrap was checked on a real YM2414. Offered upstream as pull request [#90](https://github.com/aaronsgiles/ymfm/pull/90).
> * YM2414 (OPZ): a key on starts the attack from 60 dB unless the attack rate is 63, so a re-key during the release drops about 40 dB, as on the real chip; only rate 63 reaches 0 dB at once ([#80](https://github.com/aaronsgiles/ymfm/issues/80) item 3). This follows the envelope generator of YM2414-LLE; the drop at a re-key was checked on a real YM2414. Offered upstream as pull request [#91](https://github.com/aaronsgiles/ymfm/pull/91).
> * YM2414 (OPZ): bit 7 of $20-$27 sends a channel to one of the two outputs (output 1 when set, as on the YM2151), and the channel goes to both only while bit 2 of $0A and bit 0 of $30-$37 are set; while bit 2 of $0A is clear, bits 1-0 of $30-$37 move the key code by +1, -2 or -1 semitones; these bits are only taken while bit 0 of $15 is set ([#80](https://github.com/aaronsgiles/ymfm/issues/80) items 1 and 2). Upstream sends every channel to both outputs by default; here a channel without bit 7 goes to output 0 only, as on the chip. These follow YM2414-LLE; the output selection and the +1 semitone were checked on a real YM2414. Offered upstream as pull request [#93](https://github.com/aaronsgiles/ymfm/pull/93).
> * YM2414 (OPZ): $08 keys the operators on and off as on the YM2151 ([#20](https://github.com/aaronsgiles/ymfm/issues/20)), and a $08 write no longer restores $E0-$FF from a preset memory ([#54](https://github.com/aaronsgiles/ymfm/issues/54)). Bit 6 of $20-$27 does not key on; it enables an envelope interrupt: while the envelope of the watched operator of an enabled channel is at 60 dB of attenuation or more, status bit 5 is set and the IRQ line goes active, until a $14 write with bit 6 set. These follow YM2414-LLE; the key on with $08 was checked on a real YM2414, the interrupt was not. The TX81Z firmware works this way: it keys a channel off with $08, enables this interrupt, and keys the channel on with $08 from its interrupt handler, which reads the channel from bits 4-2 of the status; bit 6 of the status for operator 2 is inferred. With this change the TX81Z firmware plays in MAME, each note keyed on from the interrupt handler. Offered upstream as pull request [#94](https://github.com/aaronsgiles/ymfm/pull/94).
> * OPN family (SSG-EG): the output inversion follows the mode register every sample, so a mode written while a note plays takes effect at once ([#50](https://github.com/aaronsgiles/ymfm/issues/50)), and hold modes 3 and 5 keep the level where the decay stopped instead of setting it to the midpoint, so some inverted holds end silent ([#49](https://github.com/aaronsgiles/ymfm/issues/49)). This follows [Nuked-OPN2](https://github.com/nukeykt/Nuked-OPN2); both were checked on a real YM2608. Offered upstream as pull request [#92](https://github.com/aaronsgiles/ymfm/pull/92).
> * YM2413 (OPLL): KSR is applied to the DP rate and to the fixed release rates (RR 7 of percussive instruments, RS 5 with sustain on) ([#78](https://github.com/aaronsgiles/ymfm/issues/78) item 3), and the modulator's envelope holds on key off instead of releasing ([#68](https://github.com/aaronsgiles/ymfm/issues/68), [#78](https://github.com/aaronsgiles/ymfm/issues/78) item 4). These follow [Nuked-OPLL](https://github.com/nukeykt/Nuked-OPLL) and [emu2413](https://github.com/digital-sound-antiques/emu2413). HH and TOM in rhythm mode release on key off at the RR of their instrument data whatever EGT is, so the built-in TOM releases faster than upstream; this follows Nuked-OPLL. Offered upstream as pull requests [#83](https://github.com/aaronsgiles/ymfm/pull/83) and [#84](https://github.com/aaronsgiles/ymfm/pull/84).
> * YM2413 (OPLL): the envelope has 7 bits of 0.375 dB: it is cut off at about 46.5 dB, SL 15 is 45 dB (upstream 93 dB), and the attack moves through the 7-bit levels ([#78](https://github.com/aaronsgiles/ymfm/issues/78) items 1 and 2). This follows Nuked-OPLL; the step, the cutoff, the sustain depth and the attack were checked on a real YM2413B. Offered upstream as pull request [#87](https://github.com/aaronsgiles/ymfm/pull/87).
> * Build warnings: `engine_timer_expired()` ignores a timer number above 1 ([#60](https://github.com/aaronsgiles/ymfm/issues/60); offered upstream as pull request [#89](https://github.com/aaronsgiles/ymfm/pull/89)), and the OPL rhythm path keeps its operator indexes in range for chips with fewer operators, within C++14 ([#72](https://github.com/aaronsgiles/ymfm/issues/72)). Neither changes the output.
> * YMF289B: `output_data` holds two values, matching `OUTPUTS` ([#69](https://github.com/aaronsgiles/ymfm/pull/69)).
> * Y8950: the ADPCM-B engine is part of the saved state (upstream saves only the FM engine), so restoring a state saved during ADPCM-B playback continues from the saved position. Offered upstream as pull request [#88](https://github.com/aaronsgiles/ymfm/pull/88).
> * Y8950: reading ADPCM-DATA ($0F) reaches external memory in memory data mode, as on the YM2608 ([#77](https://github.com/aaronsgiles/ymfm/issues/77)). Upstream passes reads of $09 instead and returns 0xFF for $0F. Offered upstream as pull request [#85](https://github.com/aaronsgiles/ymfm/pull/85).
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

