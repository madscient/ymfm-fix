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
> * YM2414 (OPZ): $08 keys the operators on and off ([#20](https://github.com/aaronsgiles/ymfm/issues/20)) as on the YM2151, but with bits 4 and 5 swapped (bit 4 keys the operator at $68, bit 5 the one at $70; checked on a real YM2414B), and a $08 write no longer restores $E0-$FF from a preset memory ([#54](https://github.com/aaronsgiles/ymfm/issues/54)). Bit 6 of $20-$27 does not key on; it enables an envelope interrupt: while the envelope of the watched operator of an enabled channel is at 60 dB of attenuation or more, status bit 5 is set and the IRQ line goes active, until a $14 write with bit 6 set. These follow YM2414-LLE; the key on with $08 was checked on a real YM2414, the interrupt was not. The TX81Z firmware works this way: it keys a channel off with $08, enables this interrupt, and keys the channel on with $08 from its interrupt handler, which reads the channel from bits 4-2 of the status; bit 6 of the status for operator 2 is inferred. With this change the TX81Z firmware plays in MAME, each note keyed on from the interrupt handler. Offered upstream as pull request [#94](https://github.com/aaronsgiles/ymfm/pull/94).
> * YM2414 (OPZ): the key code that selects the DT1 detune and the key scaling of the envelope is taken after DT2 is added, so the envelope of a note that uses DT2 can run faster; upstream takes it before. The decay and the DT1 detune were checked on a real YM2414. Offered upstream as pull request [#102](https://github.com/aaronsgiles/ymfm/pull/102).
> * CSM mode (OPM, OPN and OPL families): starting timer A (timer 1 on the OPL family) with the CSM bit set keys on as an overflow does; upstream stays silent until the first overflow. On the OPN and OPL families the envelope does not move on the sample of a CSM key on, so only an attack rate that reaches full volume at once can be heard; upstream plays slower attacks as well. The start was checked on a real YM2151, YM2608 and YM3812, and the silence of slower attacks on a real YM2608 and YM3812. A real YM2151 does sound with slower attacks, as in upstream, so the OPM keeps that. Offered upstream as pull request [#114](https://github.com/aaronsgiles/ymfm/pull/114).
> * YM2414 (OPZ), release: while bit 0 of $15 is set, a release rate of 0 is played as 11; upstream hardly lets such a note fade. The reverb rates start for all four operators of a channel once operator 4 is down to -12 dB, or -18 dB with bit 3 of its $C0-$DF register (bit 5 set), also while the key is held, stay in use until the next key on (counted separately for operators 1 and 2 and for operators 3 and 4), and are off while bit 0 of $15 is clear; upstream switches each operator on its own at -18 dB, and only after the key off. Checked on a real YM2414, with operators 1, 2 and 4; operator 3 follows YM2414-LLE. Offered upstream as pull request [#106](https://github.com/aaronsgiles/ymfm/pull/106).
> * YM2414 (OPZ): a total level written with bit 7 set moves to its new value by 1/8 of a unit every N + 1 samples, N being register $00-$07 of the channel; upstream applies it at once. Unlike on the YM2164, it stops on the target from both sides. Checked on operator 4 of a real YM2414; the rest follows YM2414-LLE. States saved by the upstream `ym2164` and `ym2414` do not load. Offered upstream as pull request [#107](https://github.com/aaronsgiles/ymfm/pull/107).
> * YM2413 (OPLL) and its relatives, test register ($0F): bit 0 plays every sounding operator at full volume, past the envelope, the volume and the tremolo. Bit 1 holds the tremolo and the vibrato at their start and the noise at 1, so the hi-hat and the snare lose their noise. Bit 3 runs the tremolo and the vibrato 64 and 1024 times as fast, the tremolo as a sawtooth, and stops all but the fastest envelope rates; which ones depends on bit 2 of the last byte written. Upstream ignores these bits. Checked on a real YM2413, except for the attack rates and the decay rates above 51 under bit 3, which follow [Nuked-OPLL](https://github.com/nukeykt/Nuked-OPLL). Offered upstream as pull request [#117](https://github.com/aaronsgiles/ymfm/pull/117).
> * OPL family, test register ($01): bit 0 plays every operator at full volume, past the envelope, the volume and the tremolo; on the YM3526, Y8950 and YM3812 a channel that has died away stays silent, from the YMF262 on it plays too. Bit 7 (bit 1 from the YMF262 on) holds the tremolo and the vibrato at their start and the noise at 1. Bit 3 (bit 4 from the YMF262 on) runs the tremolo and the vibrato 64 and 1024 times as fast; bit 4 from the YMF262 on also returns every envelope to full volume. Upstream ignores these bits. Checked on a real Y8950, YM3812 and YMF262, except for the noise and the drums, which follow [YM3812-LLE](https://github.com/nukeykt/YM3812-LLE) and [YMF262-LLE](https://github.com/nukeykt/YMF262-LLE); the YM3526, YMF278B and YMF289B are assumed to work like the others. Not offered upstream yet.
> * YM2414 (OPZ): timer B counts once every 2048 clocks, as on the YM2164; upstream counts it every 1024 clocks, as on the YM2151. This follows [YM2414-LLE](https://github.com/nukeykt/YM2414-LLE); it was not checked on a real chip. Offered upstream as pull request [#116](https://github.com/aaronsgiles/ymfm/pull/116).
> * YM2414 (OPZ), LFOs: a channel has one PM and one AM sensitivity; bit 7 of $38-$3F picks the LFO for PM and bit 2 the one for AM. Upstream keeps a second pair of sensitivities and adds the two LFOs. PM reaches as far down as up; upstream goes one step further down. The sync bits of $1B restart the LFOs once, when they are written; upstream restarts them at every key on while the bits stay set. Bit 1 of $09 holds the LFOs at their start. Checked on a real YM2414 (the square wave and the triangle, and $09 with the first LFO); the rest follows YM2414-LLE. Not offered upstream yet.
> * YM2414 (OPZ): bit 7 of $0F does not turn operator 4 of channel 8 into noise. Checked on a real YM2414. Not offered upstream yet.
> * YM2414 (OPZ): the registers and bits that the YM2151 does not have are only taken while bit 0 of $15 is set. While it is clear, $40-$5F and $C0-$DF are taken as on the YM2151 whatever their upper bits say, the fixed frequency bit of $80-$9F keeps its value, and so do the registers of the second LFO. Upstream always takes them. Checked on a real YM2414 for $40-$5F, $80-$9F and $C0-$DF; the rest follows YM2414-LLE. A program that never sets the bit gets none of the extra functions of the YM2414. Not offered upstream yet.
> * YM2414 (OPZ): $1C and $1E set two volumes for the whole chip, as attenuations of up to 23.8 dB. Bit 3 of $38-$3F picks the one that a channel uses ($1E when clear), and bits 6-5 of $A0-$BF set how much of it each operator gets (nothing, 1/4, 1/2 or all). They move to a new value in 24 ms at most, or, with bit 7 set, much slower. Upstream ignores them. Checked on a real YM2414; the size of the steps and the slow pace on the way back follow YM2414-LLE. States saved by the upstream `ym2414` do not load. Not offered upstream yet.
> * YM2414 (OPZ), envelope generator shift: an operator with a shift of 1, 2 or 3 does not go silent after a key off; it stays at -48, -24 or -12 dB. Upstream cuts it. The shift also works for the operators at $C0-$C7, where upstream leaves it out. Checked on a real YM2414 for the operators at $D8-$DF; the others follow YM2414-LLE. Not offered upstream yet.
> * YM2608 (OPNA) and YM2610 (OPNB), saved states: a restored YM2608 follows the prescaler selected in the state; upstream keeps the ratio the chip had before, so a state saved with another prescaler plays at the wrong pitch in a new chip. The YM2610 and YM2610B also save the last FM sample, which upstream leaves out, so the first few samples after a restore are right as well. States saved by the upstream `ym2610` and `ym2610b` do not load. Offered upstream as pull request [#115](https://github.com/aaronsgiles/ymfm/pull/115).
> * OPM, OPP, OPZ, OPL and OPLL families, slowest envelope rates: rates 2 to 7 follow the same four patterns as all the others, so a decay at rate 5 is 1.25 times and one at rate 7 1.75 times as fast as one at rate 4. Upstream plays rates 2 and 3, 4 and 5, and 6 and 7 at one speed each, which is right only for the OPN, whose envelope counter is shorter. Checked on a real YM2151, YM2164 and YM2414. The OPL and OPLL families follow [Nuked-OPL2-Lite](https://github.com/nukeykt/Nuked-OPL2-Lite), [Nuked-OPL3](https://github.com/nukeykt/Nuked-OPL3) and Nuked-OPLL, and the decay times in the manuals of the Y8950, YM2413 and YMF278B; so does the wave table part of the YMF278B, from its manual alone. The OPQ is unchanged, as nothing is known about it. Offered upstream as pull request [#118](https://github.com/aaronsgiles/ymfm/pull/118).
> * All families but the OPLL, which already worked this way: a decay ends only when the envelope arrives at the sustain level. If the sustain level is changed to one that the envelope has already passed, the decay goes on; upstream ends it at once. Checked on a real YM2151, YM2164 and YM2414; the OPN and OPL families follow [Nuked-OPN2](https://github.com/nukeykt/Nuked-OPN2), Nuked-OPL2-Lite and Nuked-OPL3, and the OPQ is assumed to work like the OPM. Offered upstream as pull request [#119](https://github.com/aaronsgiles/ymfm/pull/119).
> * YM2151 (OPM), YM2164 (OPP) and YM2414 (OPZ), PM of the LFO: the key scaling of the envelope and DT1 follow the pitch after PM, so an envelope with a high KS runs faster while PM is up; upstream takes the pitch before PM. With the noise waveform, AM and PM go together as at the same position of the sawtooth; upstream turns the relation around. The unused key codes 3, 7, 11 and 15 lose their pitch while PM leaves them between two notes; upstream always plays them as the next note. PM below the note is the mirror image of PM above it, and the square wave of the YM2151 and YM2164 reaches the full depth. Checked on a real YM2151, YM2164 and YM2414, except that DT1 follows, which is from [Nuked-OPM](https://github.com/nukeykt/Nuked-OPM) and YM2414-LLE. Not offered upstream yet.
> * YM2151 (OPM), YM2164 (OPP) and YM2414 (OPZ), very loud sums: the sum of the operators has 18 bits and goes around beyond that, before it is clamped to the 16 bits of the DAC. It takes 17 or more operators near full volume and in phase to get there. Upstream only clamps. Checked on a real YM2151, YM2164 and YM2414 with 32 operators in phase. Not offered upstream yet.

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

