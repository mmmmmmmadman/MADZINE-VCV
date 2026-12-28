# Building a VCV Rack 2 module

From the development practice behind the MADZINE plugin (40 modules), checked against the Rack 2 SDK on 2026-12-28.
SDK setup, Makefile and the four build targets are in `../references/build-and-analysis.md`.

## Project structure

```
MyPlugin/
  plugin.json          module list and metadata
  Makefile
  LICENSE
  src/plugin.hpp       extern Model* declarations
  src/plugin.cpp       init(): one addModel() per module
  src/MyModule.cpp     one file per module
  src/widgets/         shared knobs, labels, theme code
  res/                 SVG panels, fonts
```

## Adding a module

1. Write `src/NewModule.cpp`, ending in `Model* modelNewModule = createModel<NewModule, NewModuleWidget>("NewModule");`
2. `src/plugin.hpp`: `extern Model* modelNewModule;`
3. `src/plugin.cpp`: `p->addModel(modelNewModule);`
4. `plugin.json`: add slug, name, description and valid tags (`../references/manifest.md`).
5. Add the panel to `res/`.
6. `RACK_DIR=<SDK> make -j8` to compile; `make install` copies it into the user's Rack. Then restart Rack and test.

The slug in step 1 and step 4 must be identical, and so must the variable name in steps 1, 2 and 3.
A mismatch stops the plugin from loading, and has caused rejections.

When copying an existing module as a start, rename **every** struct in it. Two `.cpp` files with different structs of the
same name is undefined behaviour and the linker does not warn. Put file-local types in `namespace { ... }`.

## Workflow

1. Plan: inputs, outputs, parameter ranges and defaults, what happens with nothing patched.
2. Implement `process()` and state saving.
3. Lay out the panel: `layout-spec.md`, then `layout-precheck.md` before writing coordinates.
4. Review with `crash-patterns.md`.
5. Build, install, test in Rack, read `log.txt`.
6. Publish: `../SKILL.md`.

If the manual, tooltips or website repeat the same text, keep one source file and generate the rest from it.

## Plugin files

`src/plugin.hpp`:

```cpp
#pragma once
#include <rack.hpp>
using namespace rack;

extern Plugin* pluginInstance;
extern Model* modelMyModule;
```

`src/plugin.cpp`:

```cpp
#include "plugin.hpp"

Plugin* pluginInstance;

void init(Plugin* p) {
    pluginInstance = p;
    p->addModel(modelMyModule);
}
```

## Module skeleton

```cpp
#include "plugin.hpp"

struct MyModule : Module {
    enum ParamId { FREQ_PARAM, PARAMS_LEN };
    enum InputId { CLOCK_INPUT, INPUTS_LEN };
    enum OutputId { OUT_OUTPUT, OUTPUTS_LEN };
    enum LightId { LIGHTS_LEN };

    float phase = 0.f;
    int mode = 0;

    MyModule() {
        config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
        configParam(FREQ_PARAM, 0.01f, 20.f, 1.f, "Frequency", " Hz");
        configInput(CLOCK_INPUT, "Clock");
        configOutput(OUT_OUTPUT, "LFO");
    }

    void onReset(const ResetEvent& e) override {
        Module::onReset(e);  // without this the knobs do not reset
        phase = 0.f;
        mode = 0;
    }

    void process(const ProcessArgs& args) override {
        phase += params[FREQ_PARAM].getValue() * args.sampleTime;
        if (phase >= 1.f) phase -= 1.f;
        outputs[OUT_OUTPUT].setVoltage(5.f * std::sin(2.f * float(M_PI) * phase));
    }

    json_t* dataToJson() override {
        json_t* rootJ = json_object();
        json_object_set_new(rootJ, "mode", json_integer(mode));
        return rootJ;
    }

    void dataFromJson(json_t* rootJ) override {
        if (json_t* modeJ = json_object_get(rootJ, "mode"))
            mode = clamp((int) json_integer_value(modeJ), 0, 3);  // never trust a saved index
    }
};
```

The panel class goes in the same file. Positions are pixels from the top left, and the `...Centered` functions take the
centre of the component, as `layout-spec.md` does. `PanelLabel` is defined in that file.

```cpp
struct MyModuleWidget : ModuleWidget {
    MyModuleWidget(MyModule* module) {      // module is null in the module browser
        setModule(module);
        setPanel(createPanel(asset::plugin(pluginInstance, "res/MyModule.svg")));   // also sets box.size

        addChild(new PanelLabel(Vec(0, 1), Vec(box.size.x, 20), "MY MODULE", 14.f, nvgRGB(255, 200, 0)));
        addChild(new PanelLabel(Vec(10, 73), Vec(40, 14), "FREQ", 8.f, nvgRGB(255, 255, 255)));
        addParam(createParamCentered<RoundBlackKnob>(Vec(30, 100), module, MyModule::FREQ_PARAM));
        addInput(createInputCentered<PJ301MPort>(Vec(15, 362), module, MyModule::CLOCK_INPUT));
        addOutput(createOutputCentered<PJ301MPort>(Vec(45, 362), module, MyModule::OUT_OUTPUT));
    }

    void appendContextMenu(Menu* menu) override {
        MyModule* module = dynamic_cast<MyModule*>(this->module);
        if (!module) return;
        menu->addChild(new MenuSeparator);
        menu->addChild(createIndexPtrSubmenuItem("Mode", {"A", "B", "C", "D"}, &module->mode));
    }
};

Model* modelMyModule = createModel<MyModule, MyModuleWidget>("MyModule");
```

`helper.py createmodule` writes the same structure, but with positions in millimetres (`mm2px`) and four screws. The screws
collide with the title and jacks of the layout in `layout-spec.md`, so remove them if that layout is used.

Params are saved by Rack. Use `dataToJson` only for state that is not a param.

## DSP templates

Curve for envelope segments:

```cpp
float applyCurve(float x, float k) {   // keep k within -0.8 to 0.8
    x = clamp(x, 0.f, 1.f);
    if (k == 0.f) return x;
    float denominator = k - 2.f * k * x + 1.f;
    if (std::abs(denominator) < 1e-6f) return x;
    return (x - k * x) / denominator;
}
```

- It gives 0 at x = 0 and 1 at x = 1. Returning `x / denominator` instead is a real past bug: the envelope never decays to 0.
- `k < 0` moves fast at first, then slows; good for percussion decays. `k > 0` starts slowly, then speeds up.
- `applyCurve(y, -k)` is the inverse of `applyCurve(x, k)`.

Attack-decay envelope with that curve. `progress` is the position in the stage (0-1), `level` the output (0-1):

```cpp
if (trigger.process(inputs[TRIG_INPUT].getVoltage(), 0.1f, 1.f)) {
    stage = ATTACK;
    progress = applyCurve(level, -curve);   // continue from the present level; without this a retrigger clicks
}
switch (stage) {
    case ATTACK:
        progress += args.sampleTime / std::max(attackTime, 1e-3f);
        level = applyCurve(progress, curve);
        if (progress >= 1.f) { progress = 0.f; stage = DECAY; }
        break;
    case DECAY:
        progress += args.sampleTime / std::max(decayTime, 1e-3f);
        level = 1.f - applyCurve(progress, curve);
        if (progress >= 1.f) { progress = 0.f; level = 0.f; stage = IDLE; }
        break;
    case IDLE:
        break;
}
outputs[ENV_OUTPUT].setVoltage(10.f * level);
```

Clock divider. This one fires on the Nth clock; start `counter` at `division - 1` to fire on the first. `clockTrigger` is a `dsp::SchmittTrigger`, `pulse` a `dsp::PulseGenerator`:

```cpp
if (clockTrigger.process(inputs[CLOCK_INPUT].getVoltage(), 0.1f, 1.f) && ++counter >= division) {
    counter = 0;
    pulse.trigger(1e-3f);
}
outputs[OUT_OUTPUT].setVoltage(pulse.process(args.sampleTime) ? 10.f : 0.f);
```

## Practices

- Voltages: audio and bipolar modulation about +/-5 V, envelopes and gates 0-10 V, pitch 1 V/octave with 0 V = C4.
- Without a dry/wet knob, an effect outputs 100% wet. Do not add a hidden dry/wet mix to "soften" it; ask the author.
- Random values: `random::uniform()`, not `std::rand()`.
- Custom value display: give the class to `configParam`, for example
  `configParam<SpeedQuantity>(SPEED_PARAM, 0.f, 1.f, 0.5f, "Speed", "x");`. Do not delete and replace
  entries in `paramQuantities` by hand.
- Stepped knob: after `configParam`, `getParamQuantity(DIVISION_PARAM)->snapEnabled = true;`
- Time or frequency knob with an exponential scale: `configParam(TIME_PARAM, 0.f, 1.f, 0.5f, "Time", " ms", 10000.f, 1.f);`
  shows 1 ms to 10 s. In `process()` compute `std::pow(10000.f, value)` yourself; the param still holds 0 to 1.
- Bypass: for an effect call `configBypass(IN_INPUT, OUT_OUTPUT);` in the constructor. Otherwise a bypassed module outputs 0 V.
- Polyphony: decide it with the author. If the module is polyphonic, loop over `inputs[X].getChannels()`, keep state per channel
  (up to 16), call `outputs[Y].setChannels(n)`, and use the tag `Polyphonic`.
- Published param, input and output ids are fixed. Add new ones at the end of the enum.
