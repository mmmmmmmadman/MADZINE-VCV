# plugin.json reference

Source: https://vcvrack.com/manual/Manifest and the library's public review code, checked 2026-12-28.

## Template

```json
{
  "slug": "YourBrand",
  "name": "Your Brand",
  "version": "2.0.0",
  "license": "GPL-3.0-or-later",
  "brand": "Your Brand",
  "author": "Your Name",
  "authorEmail": "",
  "authorUrl": "",
  "pluginUrl": "",
  "manualUrl": "",
  "sourceUrl": "https://github.com/OWNER/REPO",
  "donateUrl": "",
  "changelogUrl": "",
  "modules": [
    {
      "slug": "Ripple",
      "name": "Ripple",
      "description": "One short sentence saying what the module does",
      "tags": ["Oscillator", "Polyphonic"]
    }
  ]
}
```

## Plugin properties

Required:

- `slug`: letters, digits, `-` and `_`; starts and ends with a letter or digit. **Never change it after release.**
- `name`: display name.
- `version`: `MAJOR.MINOR.REVISION`, no `v`. MAJOR is `2` for Rack 2. Parts compare as numbers, so 2.10.0 is newer than 2.9.0.
- `license`: an SPDX identifier (https://spdx.org/licenses/), `proprietary`, or a license URL.
- `author`: the human author or company.

Optional: `brand` (shown before module names; defaults to `name`), `description`, `authorEmail` (public, so ask first),
`authorUrl`, `pluginUrl`, `manualUrl`, `sourceUrl`, `donateUrl`, `changelogUrl`, `minRackVersion` (used by Rack 2.4.0+).

- An SPDX open-source license needs `sourceUrl`. Use the project page, not the `.git` address.
- A closed-source license should not have `sourceUrl`.
- Every URL must be `http`/`https`, contain no spaces, and open without an error.

## Module properties

Required: `slug` (unique in the plugin, never changed after release) and `name`.
Optional: `description`, `tags`, `keywords`, `manualUrl`, `modularGridUrl`, `hidden`.

- `hidden: true` hides a retired module from the browser while old patches still load. `disabled` is deprecated.
- The tag `Hardware clone` should come with `modularGridUrl`.
- Module slug/name and plugin slug/name should not share a word. The review flags shared text of 3+ letters in new modules.

## Valid tags

Only these. Names in parentheses are aliases of the same tag, so using both counts as a duplicate. Case does not matter.

Arpeggiator, Attenuator, Blank, Chorus, Clock generator (Clock), Clock modulator, Compressor, Controller,
Delay, Digital, Distortion, Drum (Drums, Percussion), Dual, Dynamics, Effect, Envelope follower,
Envelope generator, Equalizer (EQ), Expander, External, Filter (VCF, Voltage controlled filter), Flanger,
Function generator, Granular, Hardware clone (Hardware), Limiter, Logic,
Low-frequency oscillator (LFO, Low frequency oscillator), Low-pass gate (Low pass gate, Lowpass gate), MIDI,
Mixer, Multiple, Noise, Oscillator (VCO, Voltage controlled oscillator), Panning (Pan), Phaser,
Physical modeling, Polyphonic (Poly), Quad, Quantizer, Random, Recording, Reverb, Ring modulator,
Sample and hold (S&H, Sample & hold), Sampler, Sequencer, Slew limiter, Speech, Switch, Synth voice, Tuner,
Utility, Visual, Vocoder, Voltage-controlled amplifier (Amplifier, VCA, Voltage controlled amplifier), Waveshaper

Tags seen in rejected submissions, and what to consider instead:

- Modulator: Low-frequency oscillator, Function generator or Envelope generator, whichever it is
- Trigger, Generator: Clock generator, Function generator or Sequencer, whichever it is
- Envelope: Envelope generator or Envelope follower
- Synthesizer: Synth voice
- Pattern: Sequencer
- Scope, Oscilloscope: Visual
- Clock modifier: Clock modulator
- Additive: Oscillator
- CV, Stereo: no equivalent; put the word in `keywords` or `description`
