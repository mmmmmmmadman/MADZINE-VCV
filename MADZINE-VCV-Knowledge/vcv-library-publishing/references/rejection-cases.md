# Real review feedback, by theme

Collected from public VCV Library issues, mostly November-December 2026, plus the full submission history of one large
plugin from 2025 to 2026. These are observations, not official rules. Plugin names are left out.

## Release mechanics

- Version not raised. The most repeated mistake, also made by experienced authors who posted a second update shortly
  after the first was published.
- Commit hash not found, because it was never pushed or the history was rewritten.
- A branch or tag was given in place of a commit hash. Give the full SHA-1.
- Fixes were announced only in the plugin's own repository. The maintainer asked for the new hash in the library issue.
- Long AI-written comments with summaries and test results. Replies included: "Just the commit hash." A few plain lines about
  what changed were accepted in other submissions.

## Repository

- Plugin inside a subfolder of a bigger repository.
- Compiled files or large assets in Git, including in old history.
- A dependency's header missing from the repository: it built only on the author's machine.

## Manifest and names

- Invalid tags, alias duplicates, dead URLs, missing `sourceUrl`.
- `Hardware clone` without a ModularGrid link.
- "Rack" or "Modules" in the plugin name.
- Plugin and module with the same name. The plugin should be the brand and the module the individual device.
- Module names that repeat the brand.
- Several single-module plugins by one author; they were asked to merge them into one plugin.
- An AI named as the author.

## Code and platforms

- A module that supported only macOS. All modules must work on all architectures; that module was removed before release.
- Modules listed in the manifest but not in the code, and the reverse. The plugin then fails to load.
- Panels or fonts that fail to load because of a misspelled name or different case.
- Missing standard headers and Windows linker errors.
- Crash on Linux, memory leak, hang when deleting a module, NaN sizes in drawing.
- Behaviour that starts without any module in the patch.
- More than 100 static-analysis findings returned in one list. All were fixed before the next release.

## Design and rights

- Panels described as placeholder-like, labels not aligned with controls, or not polished enough for the library.
- Names, artwork or algorithms that belong to someone else. A published plugin has been taken down for this.
- Artwork derived from another product's panel.

## How to answer

1. Read the whole comment and list every request.
2. Fix all of them, then look for the same mistake in the other modules.
3. Re-run every check in SKILL.md.
4. Post the version, the new commit hash and one short line per change. Answer any question that was asked, and say so if
   something was deliberately not changed.
5. If the feedback is about taste, naming or rights, the author decides. Explain the options and wait.
