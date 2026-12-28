# VCV Rack Module Development Guide (MADZINE)

> **This document is knowledge for Claude Code to learn.**
> It captures development experience, conventions, and lessons learned from the MADZINE VCV Rack plugin project.
> All paths use placeholders — replace them with your actual project directories.

Version: 2.9.0
Last Updated: 2026-12-09

---

## Path Placeholders

| Placeholder | Description |
|------------|-------------|
| `<VCV_PROJECT_DIR>` | Your VCV Rack plugin source directory |
| `<RACK_SDK_DIR>` | VCV Rack SDK location (e.g., `~/Rack-SDK`) |
| `<VCV_UPLOAD_DIR>` | GitHub upload directory for the plugin |

---

## Mandatory Agent Usage Rules

**Important**: The following tasks MUST use their corresponding specialized agents. Do NOT handle them manually.

| Task Type | Agent | Description |
|-----------|-------|-------------|
| UI layout design & modification | `vcv-layout` | Widget component positioning, spacing, label configuration |
| Audio processing architecture | `audio-processing` | Audio engine, effects, multi-device output |
| C++ core architecture | `cpp-core-architect` | JUCE project extraction, cross-platform core library |
| GPU rendering optimization | `gpu-optimization` | Shaders, render pipelines, blend modes |
| MIDI control integration | `midi-control` | MIDI Learn, CC/Note mapping |

### Usage

When a task requires a specific agent, invoke it via the Agent tool:
```
Agent tool with subagent_type="vcv-layout"
```

### Prohibited Actions

- **Do NOT** modify code yourself after the user specifies an agent
- **Do NOT** skip agent usage claiming it's a "small change"
- **Do NOT** attempt the task yourself before using the agent

### Violation Case Record

**UniRhythm UI Layout Issue (2026-01-20)**:
- User explicitly said "use our UI Agent, don't do it yourself"
- Error: Modified code directly without using agent
- Consequence: Layout errors requiring multiple corrections
- Lesson: When a user specifies an agent, use it immediately without exception

---

## Manual Documentation Update Rules

**Important**: The single source of the manual is `Manual/modules_yaml/*.yaml` (EN / ZH / JA). After modifying it, you **MUST immediately run**:

```bash
python3 Manual/generate.py   # yaml -> src/ManualHelpData.hpp (VCV tooltips / Manual module)
```

- The VCV-side HTML manual is deprecated. The website manual (madzine-website/modules.html) is maintained by hand: sync yaml changes there (all three languages) and run `node --check` on its script.
- The old `Manual/modules/*.json` + `generate_help_data.py` + `build_manual.py` workflow no longer exists; the `Manual/modules/` panel-image folder was removed on 2026-12-10 (unused by the plugin and the website).

---

## Build Instructions

### Standard Workflow
```bash
cd <VCV_PROJECT_DIR>
RACK_DIR=<RACK_SDK_DIR> make -j8 install
```

### Common Commands
```bash
# Build only (no install)
make

# Incremental build + install
make && make install

# Check errors
make 2>&1 | grep -A5 "error:"

# Release build
make dist
```

---

## Project Structure

```
<VCV_PROJECT_DIR>/
+-- src/
|   +-- plugin.hpp              # Main header (extern Model* declarations)
|   +-- plugin.cpp              # Module registration
|   +-- widgets/
|   |   +-- KnobBase.hpp        # Knob base class
|   |   +-- Knobs.hpp           # Knob definitions
|   |   +-- PanelTheme.hpp      # Theme system
|   +-- [ModuleName].cpp        # Individual module implementations
+-- res/                        # SVG panels
+-- Manual/                     # modules_yaml/*.yaml (manual source) + generate.py
+-- plugin.json                 # Module registry
+-- Makefile
+-- MADZINE_DESIGN_SPECIFICATION.md
+-- VCV_UI_SPECIFICATION.md
```

---

## Adding a New Module

1. **Create module file**
   ```bash
   cp src/ExistingModule.cpp src/NewModule.cpp
   ```

2. **Register the module**
   - `src/plugin.hpp`: `extern Model* modelNewModule;`
   - `src/plugin.cpp`: `p->addModel(modelNewModule);`

3. **Update plugin.json**
   ```json
   {
     "slug": "NewModule",
     "name": "New Module",
     "description": "Description",
     "tags": ["Tag1"]
   }
   ```

4. **Create SVG panel**
   ```bash
   cp res/ExistingModule.svg res/NewModule.svg
   ```

5. **Build and test**
   ```bash
   make && make install
   ```

---

## Dependencies

- **Rack SDK**: VCV Rack core API
- **SST Filters**: Surge XT filters (oversampling)
- **SST Basic Blocks**: Surge XT basic components

---

## Version Number Convention

`Major.Minor.Patch` (e.g., 2.3.6)
- Major: Breaking changes
- Minor: New modules or features
- Patch: Bug fixes

Update location: `"version"` field in `plugin.json`

---

## Release Process

> Full publishing guide for any plugin (first submission, updates, rejections, checking scripts):
> [`vcv-library-publishing/SKILL.md`](vcv-library-publishing/SKILL.md). The steps below are the MADZINE short version.

1. Run the three static-analysis scripts in `tools/static_analysis/` (cppcheck, clang-tidy clang-analyzer-*, manifest check)
2. Update the version in `plugin.json` (the only place), README version and changelog; re-check plugin.json descriptions of changed modules
3. Commit and push to GitHub
4. Post `Version:` and `SHA:` (full 40-character commit hash) plus a change summary in the VCV Library submission thread
5. If the reviewer opens an issue, fix it and reply there with the new SHA

Past rejections (issues #1-#10): invalid plugin.json tags, URL 404, SVG filename case mismatch (twice, Linux is case-sensitive), manifest module not defined in code (twice), build warnings, 109 static-analysis findings.

---

## DSP Design Principles

### Dry/Wet Mix Rules

- Unless there is a dedicated dry/wet knob, always implement as **100% wet**
- If your implementation uses dry/wet mixing (crossfade, dry/wet blend), confirm with the user first
- Do NOT silently add implicit dry/wet crossfading to "soften" an effect

---

## Known Issues & Notes

### Website Manual (modules.html) Editing Notes

The VCV-side HTML manual and the `build_manual.py` version-number workflow are retired. These lessons still apply to the hand-maintained website manual:
- When deleting HTML elements, also delete the JavaScript that references them; a `null` error breaks all click handling.
- When removing code blocks, keep braces `{}` paired.
- Translation strings stay single-line; use `\n` for line breaks.
- After each edit, extract the script section and run `node --check`.
- Dual cards (Manual red / Quick Reference blue): hover transforms must keep every base-state function (write `scale()` and `translate()` together); the bottom-card selector needs higher specificity.

### UniversalRhythm Array Out-of-Bounds Crash (Fixed in v2.3.7)

**Problem**: VCV Rack crashes ~4 seconds after launch with `EXC_BAD_ACCESS (SIGBUS)` / `KERN_PROTECTION_FAILURE`.

**Root Causes**:
1. **`accents[useStep]` direct index overflow**: When `fillActive = true`, `useStep` may exceed the `accents` vector's actual size
2. **`fillStep` uses wrong pattern length**: Uses fixed `fillPatterns.patterns[0].length` instead of the current role's pattern length

**Fix**:
```cpp
// Fix 1: Safe index
bool accent = primaryPattern.accents[useStep % primaryPattern.length];

// Fix 2: Use corresponding role's pattern length + bounds checking
int fillPatternLen = static_cast<int>(fillPatterns.patterns[voiceBase].length);
int fillStep = fillActive ? (fillPatternLen - fillStepsRemaining) : step;
if (fillActive && fillStep < 0) fillStep = 0;
if (fillActive && fillStep >= fillPatternLen) fillStep = fillPatternLen - 1;
```

**Prevention**:
- When accessing `std::vector` with externally computed indices, always use `% length` or bounds checking
- When multiple patterns have different lengths, ensure you use the correct pattern length for index calculation
- Fill pattern lengths may differ from normal pattern lengths — pay special attention

---

## References

### Internal Documents
- `MADZINE_DESIGN_SPECIFICATION.md` — Design spec (knobs, labels, layout)
- `VCV_UI_SPECIFICATION.md` — Complete VCV Rack UI layout specification

### External Resources
- [VCV Rack Official Documentation](https://vcvrack.com/manual/)
- [Plugin Development Tutorial](https://vcvrack.com/manual/PluginDevelopmentTutorial)

---

## Contact

- GitHub: https://github.com/mmmmmmmadman/MADZINE-VCV
- Email: madzinetw@gmail.com
