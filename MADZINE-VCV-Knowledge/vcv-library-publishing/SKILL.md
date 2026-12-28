---
name: vcv-library-publishing
description: Build VCV Rack 2 modules and publish them in the VCV Library. Use when someone wants to create or change a Rack module, lay out a panel, review crashes, submit a plugin, release a new version, prepare plugin.json, or fix a rejection from the VCV Library team (version not newer, invalid tags, build failure, static-analysis findings, broken URLs, missing modules).
---

# Building and publishing VCV Rack plugins

For an AI helping a plugin author. This file covers publishing and is enough on its own for that.

| Task | Read |
|---|---|
| Create a module or add a feature | `development/guide.md` |
| Design or fix a panel | `development/layout-spec.md`, then `development/layout-precheck.md` |
| Review for crashes, or handle a crash report | `development/crash-patterns.md` |
| Publish, update, or answer a rejection | this file, with `references/` for detail |

`agents/` holds four optional agent definitions, and `scripts/` holds two checkers. Facts were checked on 2026-12-28. Rules can change, so
re-read the sources at the end if something does not match.

Labels used here: **[official]** = VCV documentation or the library's public review code.
**[experience]** = seen in real submissions and maintainer replies, not a written rule.

## Ground rules for the AI

1. Pushing to GitHub, opening an issue and posting a comment are public actions in the author's name.
   Show the author the exact text and target, and get a clear yes before each one.
2. Never rewrite pushed history, delete a repository or remove a published module without explicit approval.
3. Never say "ready" for something you did not run. List what was tested, on which system, and what was not.
4. The author is the human. Do not put an AI in the `author` field.
5. Library comments contain the version, the commit hash and a few short lines on what changed for users.
   No test reports, file lists or long AI write-ups: maintainers have complained about those. [experience]
6. Talk to the author in their own language and at their technical level.

## How it works

- The library is the GitHub repository `VCVRack/library`. Each open-source plugin has **one issue**, and
  the issue title is the plugin **slug**. The same issue is used for every later update. [official]
- The author gives a **commit hash**. VCV checks out that commit, reviews it, builds it for `lin-x64`,
  `win-x64`, `mac-x64` and `mac-arm64`, tests it in Rack, and publishes it. The author does not
  upload builds. [official]
- After publishing, the issue gets a "Published ..." comment and is closed. A closed issue is normal:
  post the next update there anyway. [official + experience]
- Closed-source plugins, free or paid, do not use GitHub issues. Contact https://vcvrack.com/support. [official]

## Step 0: find out where the author is

Work these out from the files and GitHub before asking the author:

- Is `plugin.json` at the repository root? What are its `slug`, `version` and `license`?
- Is it already published? `https://raw.githubusercontent.com/VCVRack/library/HEAD/manifests/<slug>.json`
  (404 = not published; otherwise its `version` is the one to beat).
- Is there already an issue?
  `gh issue list -R VCVRack/library --state all --search "<slug> in:title"` (match the title exactly)
- Read the newest comments in that issue. An unanswered maintainer request comes first.

Then follow A (first submission) or B (update).

## A. First submission

1. **Licensing and originality.** Do this first, because it can stop the whole submission.
   - Rack plugins are normally `GPL-3.0-or-later` or use VCV's Non-Commercial Plugin License Exception.
     Read https://vcvrack.com/manual/PluginLicensing with the author.
   - Do not copy another product's brand name, model name, logo, panel design or component layout
     without permission. [official]
   - Check the license of every bundled library, font, sample and image.
2. **Names are permanent.** The plugin slug and every module slug can never change after release, because
   users' patches store them. [official] Settle them now:
   - The plugin slug/name is the author's brand or collection, not one module's name.
   - No "VCV", "Rack" or "Modules" in the plugin slug or name.
   - A module name should not repeat the brand; Rack already shows the brand next to it.
   - Put all modules in one plugin unless there is a technical or legal reason not to.
3. **Repository layout.** One repository = one plugin, with `plugin.json` and `Makefile` at the root (not in
   a subfolder). Commit sources, `res/`, license files, and dependencies (as submodules or source).
   Do not commit builds (`plugin.dylib`, `.so`, `.dll`, `build/`, `dist/`), `.DS_Store`, or files over 1 MiB.
   Deleting a binary later leaves it in history; for a new project a clean repository is simplest.
4. **Manifest.** Fill in `plugin.json` using `references/manifest.md`.
5. Commit, then run **Checks before every submission**, part 1.
6. Push (with approval), then run part 2. Get the full 40-character hash: `git rev-parse HEAD`.
7. Open an issue at https://github.com/VCVRack/library/issues (with approval).
   Title: the slug, exactly. Body:

   ```
   https://github.com/OWNER/REPO
   Commit: FULL_40_CHARACTER_COMMIT_HASH

   One or two lines: what the plugin is and which modules it contains.
   ```

   The URL and hash are required; the description is optional.

## B. Update

1. Look up the published version (Step 0).
2. **Raise `version` in `plugin.json` above it.** Bug fixes only: `2.3.0` to `2.3.1`. New features or
   modules: `2.3.0` to `2.4.0`. The first number stays `2` for Rack 2.
3. Do not remove or rename published modules. To retire one, keep it and set `"hidden": true`.
   Do not reorder or remove params, inputs, outputs or lights in the enums; append new ones at the end,
   because patches store params and cables by index.
4. Commit, with the version change **in or before** the commit you submit, then run **Checks before every submission**, part 1.
5. Push (with approval), then run part 2.
6. Comment on the plugin's **existing** library issue (with approval). Do not open a second issue.
   Officially only the hash is required. A short list of changes is common in published updates and shows what is new:

   ```
   SLUG 2.4.0 update
   Commit: FULL_40_CHARACTER_COMMIT_HASH

   - Module A: what is new, in one line
   - Module B: what was fixed, in one line
   ```

   List only changes that are really in that commit since the last published version. `git log` and the diff
   decide this, not memory: something added and then reverted must not be listed.

**Once a version is published, that number is used up.** Any further change, even an hour later, needs a
new number. If a submission was rejected before publishing, the same number can be kept.

## Checks before every submission

Run them in this order, and re-run after any change. A new commit means a new hash.

### Part 1: committed, not pushed yet

1. **Preflight script** (Python 3.9+, read-only):
   `python3 scripts/preflight.py /path/to/plugin --before-push`
   Fix every FAIL. Judge every WARN and tell the author about the ones you leave. Without Python, check
   by hand: version vs library, valid tags, URLs open, `plugin.json` modules = `createModel` slugs =
   `addModel` calls, asset file names match **including upper/lower case**, everything committed and pushed.
2. **Fresh-clone build.** This catches missing files and submodules, a common cause of build failure:
   ```
   git clone --recursive /path/to/plugin /some/new/folder/SLUG
   cd /some/new/folder/SLUG && git checkout COMMIT && git submodule update --init --recursive
   RACK_DIR=/path/to/Rack-SDK make -j8 dist
   ```
   No spaces in the path. A build on one system does not prove the others; see `references/build-and-analysis.md`.
3. **Test in Rack.** Install, then open every module. Confirm: the panel shows in the module browser
   (there `module` is null), save and reload work, Initialize and Randomize work, deleting the module does
   not hang, nothing crashes. Then read `log.txt` in the Rack user folder for warnings about this plugin.
4. **Static analysis.** `bash scripts/run_cppcheck.sh /path/to/plugin /path/to/Rack-SDK`, plus clang-tidy.
   VCV has returned plugins with long lists of findings, so do this before submitting. [experience]
   Exit code 2 or "NOT ANALYSED" is not a pass.
5. **Look at the panels.** Text aligned with its controls, nothing overlapping or cut off, no placeholder
   art. Maintainers have rejected plugins on visual quality. [experience] The author should judge this.

### Part 2: pushed, before posting

1. Run `python3 scripts/preflight.py /path/to/plugin` without `--before-push`. It must show 0 FAIL.
2. Open the commit on GitHub in a browser without logging in: a private repository fails here.
3. Compare the hash in the text you are about to post with `git rev-parse HEAD`.

## After submitting

- Wait for a reply in the library issue. No review time is documented; do not promise one.
- If changes are requested: fix **all** items, re-run the checks, push, and comment in the format of B **in the library
  issue**. Replying only in the plugin's own repository can be missed. [experience]
- Never force-push over a submitted commit; VCV must be able to fetch it.
- It is live when the issue says "Published" or the library manifest shows the new version.

## Rejection messages and what to do

| Message or symptom | Cause | Fix |
|---|---|---|
| `X 2.8.0 is not newer than version 2.8.0 in the library. Increment "version" in plugin.json.` | That version is already published | Raise `version`, commit, push, comment in the format of B. Re-posting the old hash cannot work: the old number is inside that commit |
| Version needs to be updated | Same as above | Same as above |
| Commit does not seem to be in the source repo | Not pushed, wrong repository, or history rewritten | Push, open the commit on GitHub to confirm, post the full hash |
| Repository does not contain `plugin.json` at its root | Plugin is in a subfolder | Give the plugin its own repository |
| Invalid / duplicate tag | Tag not in the official list, or an alias of another tag | Use the list in `references/manifest.md` |
| URL error / 404 | A manifest link is dead or private | Fix or remove the link |
| Module is in the manifest but not defined (or the reverse) | `plugin.json` and `addModel` disagree | Make both lists identical |
| Could not load SVG / font | Missing file or wrong case; Linux is case-sensitive | Commit the file with the exact name |
| Missing header while building | Dependency not committed or not a submodule, or a missing `#include` | Add it; repeat the fresh-clone build |
| Module missing on Linux or Windows | Code only supports one system | All modules must work on all four targets; port it or leave it out |
| Static-analysis list | See `references/build-and-analysis.md` | Fix by category, re-run, submit a new hash |
| Blank preview | `draw()` returns early when `module` is null | Draw the static parts first, then check `module` |

More cases: `references/rejection-cases.md`.

## Sources

- Submission rules: https://github.com/VCVRack/library (README; review code in `library.py` and `py/`)
- Manifest and tags: https://vcvrack.com/manual/Manifest
- Licensing: https://vcvrack.com/manual/PluginLicensing
- Building: https://vcvrack.com/manual/Building and https://vcvrack.com/manual/PluginDevelopmentTutorial
- Panels: https://vcvrack.com/manual/Panel
- Four-platform builds: https://github.com/VCVRack/rack-plugin-toolchain
