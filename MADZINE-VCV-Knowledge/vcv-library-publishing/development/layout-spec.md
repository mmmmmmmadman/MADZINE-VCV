# Panel layout specification

This is the MADZINE design system: one brand's choices, proven over 40 modules, **not VCV rules**. If the author has
finished modules or their own style, those win over this file. Take the measurements and method, and replace the colours
and brand line with the author's own identity. Do not copy the MADZINE name or its panels onto another product.

All values are Rack pixels. Code coordinates start at the top left. Draw the SVG in the same unit, so that both agree:
`<svg width="120" height="380" viewBox="0 0 120 380">` for 8 HP. This layout has no panel screws; there is no room for them.

## Panel size

1 HP = 15 px (5.08 mm). Height = 380 px (128.5 mm). Do not use 15.24 px per HP: Rack rounds the panel to whole HP, so a 32 HP
panel drawn that way becomes 33 HP, and 40 HP becomes 41 HP.

| HP | 4 | 6 | 8 | 12 | 16 | 32 | 40 |
|---|---|---|---|---|---|---|---|
| Width | 60 | 90 | 120 | 180 | 240 | 480 | 600 |

## Zones

| Y | Zone | Content |
|---|---|---|
| 0-30 | Title | Module name, then brand |
| 30-330 | Controls, dark background | Knobs, buttons, displays, CV inputs next to their knob |
| 330-380 | I/O, white background | Main outputs and inputs |

White-area jack positions:

- **One row:** jack centre Y = 362, label box `Vec(x, 336)`, height 14.
- **Two rows:** jack centres Y = 343 and Y = 368, labels beside the jacks.

## Text

| Use | Size | Bold | Colour |
|---|---|---|---|
| Module name | 14 (10-12 if long) | yes | brand colour or white |
| Brand line | 10 | no | brand colour, orange (255, 200, 0) |
| Control label, dark area | 8 | yes | white (255, 255, 255) |
| Output label, white area | 7 | yes | pink (255, 133, 133) |
| Other label, white area | 7 | yes | black (0, 0, 0) |
| Large background letter | 32 or more | yes | grey (160, 160, 160) |

- Title boxes: name at `Vec(0, 1)`, brand at `Vec(0, 13)` to `Vec(0, 16)`, both `Vec(box.size.x, 20)`. Use one value across the plugin.
- Write full words: TIMELINE, FREQ, DECAY, not TL, F, D. If a word does not fit, change the layout.
- Pink on white has low contrast (about 2.4:1). It is a brand choice; with other colours, check that labels stay readable.
- Text inside an SVG must be converted to paths. The simplest way is to draw labels in code with this class, once per plugin:

```cpp
struct PanelLabel : TransparentWidget {
    std::string text;
    float fontSize;
    NVGcolor color;

    PanelLabel(Vec pos, Vec size, std::string text, float fontSize, NVGcolor color)
        : text(text), fontSize(fontSize), color(color) {
        box.pos = pos;
        box.size = size;
    }

    void draw(const DrawArgs& args) override {
        std::shared_ptr<window::Font> font = APP->window->loadFont(asset::system("res/fonts/Nunito-Bold.ttf"));
        if (!font || font->handle < 0) return;
        nvgFontFaceId(args.vg, font->handle);
        nvgFontSize(args.vg, fontSize);
        nvgTextLetterSpacing(args.vg, 0.f);
        nvgTextAlign(args.vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(args.vg, color);
        nvgText(args.vg, box.size.x / 2.f, box.size.y / 2.f, text.c_str(), nullptr);
    }
};
```

`Nunito-Bold.ttf` and `DejaVuSans.ttf` come with Rack. For another font, put a file whose license allows it in `res/fonts/`
and load it with `asset::plugin(pluginInstance, ...)`.

## Components

| Component | Size | Use |
|---|---|---|
| Large knob | 37 | Main feature control |
| Standard knob | 30 | Primary parameter |
| Compact knob | 26 | Primary parameter in tight layouts, secondary, stepped values |
| Small knob | 21 | Tight spaces |
| Trimmer | 20 | Fine tuning |
| Jack (`PJ301MPort`) | about 24 | All inputs and outputs |

These knob sizes are the plugin's own knobs. The nearest ones built into Rack: `RoundLargeBlackKnob` (about 36),
`RoundBlackKnob` (about 28), `RoundSmallBlackKnob` (about 23) and `Trimpot` (about 18). Use those unless the author has custom knobs.

Use one look per role: primary, CV amount, secondary, stepped.

## Labels sit above their component

What matters is where the **text** lands, not the box. Text drawn with `NVG_ALIGN_MIDDLE` is centred at
`box.pos.y + box.size.y / 2`. Distance from the text centre up from the component centre, measured in finished modules:

| Component | Text centre above component centre |
|---|---|
| Jack | 16 to 19 |
| 26 knob | 17 to 20 |
| 30 knob | 20 |
| 37 knob | 24 |
| Other size | half the diameter + half the font size + 1 to 2 |

So: `box.pos.y = componentY - distance - box.size.y / 2` and `box.pos.x = componentX - box.size.x / 2`.
Example: jack at Y = 362, distance 19, box height 14 gives box top 336. Pick one distance per component type and one box height,
and keep both through the plugin.

## Spacing

- Component centres stay 15 px or more from the left and right edges.
- Jacks: 25 px or more apart vertically, 26 px horizontally.
- Knobs: diameter + 2 px or more.
- Knob to its CV jack: about 38 px vertically or 28 px horizontally.
- Align components that share a row or column exactly.
- `addChild` order is drawing order. Add background letters before knobs, and never leave a label under a component.

Tracks: `centreX = (t + 0.5) * trackWidth`, commonly 60 px (4 HP) per track. A full 16 HP mixer strip that works, as centre Y values:
input 59, meter 71-79, level knob 123, level CV 161, duck knob 216, duck input 254, buttons 292, trigger input 316,
outputs 343 and 368.

## Repeating blocks

Do not just divide the space by the number of blocks.

1. Measure one block from the top of its highest label to the bottom of its lowest jack.
2. Block spacing = that height + at least 6 px.
3. Check that the last block ends above Y = 330.
4. If it does not fit, change other areas or the panel width, or ask the author. Do not shrink the gap to zero.

## Themes

If the plugin has several panel colours, save the choice in `dataToJson`, clamp it in `dataFromJson`, offer it in the context
menu, and check label contrast in every theme. Every theme file must exist for every panel width in use; a missing
combination only shows up at run time.
