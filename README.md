# DAWAAAH! Tools

Nine modules for VCV Rack 2, taken from the tools of the DAWAAAH! studio.

![The modules](docs/modules.png)

| Module | What it does |
|---|---|
| **RADAR** | Circular sequencer. Draw shapes on the dial; every corner the hand passes fires its note. |
| **ORBIT** | Gravity sequencer. Launch balls around a sun; they play when they collide. |
| **BOUNCE** | Balls falling on a floor of notes, from a scale or a chord. The dice, or a trigger into RANDOM, gives every ball a new direction and gravity. |
| **ARPEGGIATOR** | 7 modes, 1 to 4 octaves, swing, hold, clocked or free running. |
| **OSCILLOSCOPE** | Phosphor tube display, Y-T and X-Y, with stereo pan, rotate and orbit. |
| **VOCAL TUNE** | Pitch correction to a scale or to the notes you patch in. |
| **COMB** | Stereo comb filter tuned with V/OCT. |
| **VOCODER** | 16, 24 or 32 bands with a built-in 8-voice synth, 4 LFOs and an envelope follower. |
| **RETRIGGER** | Loops what is playing, on the clock grid, from 1/1 to 1/64. |

## Good to know

- **Eight outputs.** In RADAR, ORBIT and BOUNCE, the numbers 1 to 8 in each row of the list choose which outputs that
  shape or ball is sent to. Each output has its own gate, trigger and V/OCT. The ALL outputs carry every note, in poly.
- **Clock.** One pulse per quarter note by default. For faster clocks, right-click the module and set *pulses per beat*.
- **Chain.** In RADAR and ORBIT, type the order of the sequences in the CHAIN field: `1 1 2x4 3`.
- **Vocoder modulation.** Right-click any knob to move it with an LFO, the voice envelope or the CV 1-4 inputs.
- **RETRIGGER.** Hold RETRIG (or send it a gate). The first pass is the live sound being grabbed; then it repeats.

## Building

With the [Rack SDK](https://vcvrack.com/manual/Building): `RACK_DIR=<Rack SDK folder> make dist`. No other dependencies.

The VT323 font is by Peter Hull, under the SIL Open Font License (see `res/VT323-OFL.txt`).

## License

GPL-3.0-or-later. See [LICENSE](LICENSE).
