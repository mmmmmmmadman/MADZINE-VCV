#!/usr/bin/env python3
"""Preflight check for a VCV Rack 2 plugin before requesting a VCV Library release.

Usage:
    python3 preflight.py /path/to/plugin                # full check (needs network), after pushing
    python3 preflight.py /path/to/plugin --before-push  # the same, but 'not pushed yet' is not an error
    python3 preflight.py /path/to/plugin --offline  # skip library version and URL checks

Python 3.9+ standard library only. Reads the plugin; never modifies it.
Exit code: 0 = no FAIL, 1 = at least one FAIL, 2 = could not run.

FAIL = known to block or break a release.
WARN = a reviewer is likely to raise it, or a human must judge it.
"""

import argparse
import json
import os
import re
import subprocess
import sys
import urllib.error
import urllib.request
from difflib import SequenceMatcher

LIBRARY_MANIFEST = "https://raw.githubusercontent.com/VCVRack/library/HEAD/manifests/{}.json"
USER_AGENT = "Mozilla/5.0 (compatible; plugin-preflight)"
SLUG_RE = re.compile(r"[A-Za-z0-9](?:[A-Za-z0-9_-]*[A-Za-z0-9])?")

# Canonical tag first, accepted aliases after it.
# Source: https://vcvrack.com/manual/Manifest#modules-tags (checked 2026-12-28)
TAGS = """
Arpeggiator|Attenuator|Blank|Chorus|Clock generator,Clock|Clock modulator|Compressor|Controller
Delay|Digital|Distortion|Drum,Drums,Percussion|Dual|Dynamics|Effect|Envelope follower
Envelope generator|Equalizer,EQ|Expander|External|Filter,VCF,Voltage controlled filter|Flanger
Function generator|Granular|Hardware clone,Hardware|Limiter|Logic
Low-frequency oscillator,LFO,Low frequency oscillator|Low-pass gate,Low pass gate,Lowpass gate
MIDI|Mixer|Multiple|Noise|Oscillator,VCO,Voltage controlled oscillator|Panning,Pan|Phaser
Physical modeling|Polyphonic,Poly|Quad|Quantizer|Random|Recording|Reverb|Ring modulator
Sample and hold,S&H,Sample & hold|Sampler|Sequencer|Slew limiter|Speech|Switch|Synth voice|Tuner
Utility|Visual|Vocoder|Voltage-controlled amplifier,Amplifier,VCA,Voltage controlled amplifier
Waveshaper
"""
TAG_MAP = {}
for _group in TAGS.strip().replace("\n", "|").split("|"):
    _names = _group.split(",")
    for _name in _names:
        TAG_MAP[_name.lower()] = _names[0]

BINARY_EXT = {".dll", ".so", ".dylib", ".exe", ".a", ".lib", ".o", ".obj", ".zip", ".tar", ".gz",
              ".tgz", ".bz2", ".xz", ".7z", ".rar", ".zst", ".vcvplugin"}
JUNK = {".DS_Store", "Thumbs.db", ".env", ".vscode", ".idea", ".vs", "node_modules",
        "__pycache__", "build", "dist"}

SOURCE_EXT = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".mm", ".svg", ".ttf", ".otf", ".wav"}

counts = {"FAIL": 0, "WARN": 0, "OK": 0, "SKIP": 0}


def report(level, message):
    counts[level] += 1
    print(f"[{level}] {message}")


def git(root, *args):
    """Return git stdout, or None if the command fails."""
    result = subprocess.run(["git", "-C", root, *args], capture_output=True, text=True)
    return result.stdout if result.returncode == 0 else None


def fetch(url):
    """Return (status, body). status 0 means there was no HTTP response."""
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    try:
        with urllib.request.urlopen(request, timeout=20) as response:
            return response.status, response.read(4_000_000)
    except urllib.error.HTTPError as error:
        return error.code, b""
    except Exception as error:  # DNS, TLS, timeout, malformed URL
        return 0, str(error).encode()


def version_tuple(version):
    return tuple(int(part) for part in version.split("."))


def strip_comments(code):
    """Remove C/C++ comments but keep string literals intact."""
    pattern = re.compile(r'"(?:\\.|[^"\\\n])*"|//[^\n]*|/\*.*?\*/', re.S)
    return pattern.sub(lambda m: m.group(0) if m.group(0).startswith('"') else " ", code)


def check_manifest(manifest):
    for key in ("slug", "name", "version", "license", "author"):
        if not manifest.get(key):
            report("FAIL", f"plugin.json: required property '{key}' is missing or empty")

    slug = manifest.get("slug", "")
    if slug and not SLUG_RE.fullmatch(slug):
        report("FAIL", f"plugin.json: invalid plugin slug '{slug}'")

    version = manifest.get("version", "")
    if version and not re.fullmatch(r"\d+\.\d+\.\d+", version):
        report("FAIL", f"version '{version}' is not MAJOR.MINOR.REVISION (no 'v' prefix)")
    elif version and not version.startswith("2."):
        report("FAIL", f"version '{version}': MAJOR must be 2 for Rack 2")

    for key in ("slug", "name"):
        for word in ("vcv", "rack", "modules"):
            if word in manifest.get(key, "").lower():
                report("WARN", f"plugin {key} contains the redundant word '{word}' "
                               "(do NOT change the slug if the plugin is already published)")

    if re.search(r"\b(claude|chatgpt|copilot|gemini|openai|anthropic)\b", manifest.get("author", ""), re.I):
        report("WARN", "'author' names an AI tool; reviewers ask for the human author only")

    license_id = manifest.get("license", "")
    is_url = license_id.startswith(("http://", "https://"))
    if license_id.lower() != "proprietary" and not is_url and not manifest.get("sourceUrl"):
        report("WARN", "open-source license but no 'sourceUrl'")

    seen = set()
    for module in manifest.get("modules", []):
        mslug = module.get("slug", "")
        if not mslug or not SLUG_RE.fullmatch(mslug):
            report("FAIL", f"module slug '{mslug}' is missing or invalid")
        if mslug in seen:
            report("FAIL", f"module slug '{mslug}' is listed twice")
        seen.add(mslug)
        if not module.get("name"):
            report("FAIL", f"module '{mslug}' has no name")
        if "disabled" in module:
            report("WARN", f"module '{mslug}': 'disabled' is deprecated, use 'hidden'")

        tags = module.get("tags", [])
        invalid = [tag for tag in tags if tag.lower() not in TAG_MAP]
        if invalid:
            report("FAIL", f"module '{mslug}': invalid tags {invalid}")
        canonical = [TAG_MAP[tag.lower()] for tag in tags if tag.lower() in TAG_MAP]
        for tag in sorted({tag for tag in canonical if canonical.count(tag) > 1}):
            report("WARN", f"module '{mslug}': duplicate tag '{tag}' (aliases count as duplicates)")
        if "Hardware clone" in canonical and not module.get("modularGridUrl"):
            report("WARN", f"module '{mslug}': 'Hardware clone' tag without 'modularGridUrl'")
    if not seen:
        report("FAIL", "plugin.json lists no modules")
    return seen


def check_naming(manifest, new_slugs):
    """Naming overlap matters for modules that are not in the library yet."""
    brand = manifest.get("brand") or manifest.get("name", "")
    for module in manifest.get("modules", []):
        if module.get("slug") not in new_slugs:
            continue
        for key in ("slug", "name"):
            a, b = module.get(key, "").lower(), manifest.get(key, "").lower()
            match = SequenceMatcher(None, a, b, autojunk=False).find_longest_match(0, len(a), 0, len(b))
            shared = a[match.a:match.a + match.size].strip()
            if len(shared) >= 3 or (shared and shared in (a, b)):
                report("WARN", f"new module {key} '{module.get(key)}' and plugin {key} "
                               f"'{manifest.get(key)}' share '{shared}'")
        if brand and brand.lower() in module.get("name", "").lower():
            report("WARN", f"Rack would display '{brand} {module['name']}' (brand repeated)")


def check_library(manifest, slugs, offline):
    """Compare with the published manifest. Returns module slugs new to the library."""
    if offline:
        report("SKIP", "library version comparison and new-module naming checks (--offline)")
        return set()
    status, body = fetch(LIBRARY_MANIFEST.format(manifest.get("slug", "")))
    if status == 404:
        report("OK", "plugin is not in the library yet: this is a first submission")
        return set(slugs)
    if status != 200:
        report("FAIL", f"could not read the library manifest (HTTP {status}); version NOT verified")
        return set()
    published = json.loads(body)
    ours, theirs = manifest.get("version", ""), published["version"]
    try:
        newer = version_tuple(ours) > version_tuple(theirs)
    except ValueError:
        report("FAIL", f"cannot compare versions '{ours}' and '{theirs}'")
        newer = None
    if newer is True:
        report("OK", f"version {ours} is newer than the library's {theirs}")
    elif newer is False:
        report("FAIL", f"version {ours} is not newer than the library's {theirs}: "
                       "increment 'version' in plugin.json, commit, push, and submit the NEW hash")
    published_slugs = {module["slug"] for module in published.get("modules", [])}
    removed = sorted(published_slugs - slugs)
    if removed:
        report("FAIL", f"published modules removed or renamed, which breaks users' patches: {removed}")
    new = slugs - published_slugs
    if new:
        report("OK", f"new modules in this release: {sorted(new)}")
    return new


def check_urls(manifest, offline, before_push):
    if offline:
        report("SKIP", "URL checks (--offline)")
        return
    urls = {}
    for key in ("authorUrl", "pluginUrl", "manualUrl", "sourceUrl", "donateUrl", "changelogUrl"):
        if manifest.get(key):
            urls.setdefault(manifest[key], []).append(key)
    if manifest.get("license", "").startswith("http"):
        urls.setdefault(manifest["license"], []).append("license")
    for module in manifest.get("modules", []):
        for key in ("manualUrl", "modularGridUrl"):
            if module.get(key):
                urls.setdefault(module[key], []).append(f"{module.get('slug')}.{key}")
    bad = 0
    for url, used_by in urls.items():
        status, body = fetch(url.split("#")[0])
        if status == 200:
            continue
        bad += 1
        # Some sites refuse scripts, so only a definite "not found" is a failure.
        level = "FAIL" if status in (404, 410) else "WARN"
        if before_push and used_by == ["sourceUrl"]:
            level = "WARN"  # the repository may not be public yet
        detail = f"HTTP {status}" if status else body.decode(errors="replace")
        report(level, f"URL {url} ({', '.join(used_by[:3])}): {detail}")
    if urls and not bad:
        report("OK", f"{len(urls)} URLs respond")


def check_code(root, slugs, tracked):
    code = ""
    for directory, dirs, files in os.walk(os.path.join(root, "src")):
        dirs[:] = [d for d in dirs if d not in JUNK]
        for name in files:
            if name.endswith((".cpp", ".hpp", ".h", ".cc", ".cxx", ".mm")):
                with open(os.path.join(directory, name), encoding="utf-8", errors="ignore") as handle:
                    code += strip_comments(handle.read()) + "\n"
    if not code:
        report("WARN", "no source found in src/; module and asset checks skipped")
        return

    models = dict(re.findall(r'(\w+)\s*=\s*(?:rack::)?createModel\s*<[^;"]*>\s*\(\s*"([^"]+)"', code))
    defined = set(models.values())
    added = set(re.findall(r"addModel\s*\(\s*(\w+)\s*\)", code))
    if not defined:
        report("WARN", "no createModel<...>(\"slug\") found; compare manifest and code by hand")
    else:
        missing = sorted(slugs - defined)
        extra = sorted(defined - slugs)
        unregistered = sorted(s for var, s in models.items() if added and var not in added)
        if missing:
            report("FAIL", f"in plugin.json but no createModel in code: {missing}")
        if extra:
            report("FAIL", f"in code but not in plugin.json: {extra}")
        if unregistered:
            report("FAIL", f"createModel exists but no addModel call: {unregistered}")
        if not (missing or extra or unregistered):
            report("OK", f"{len(slugs)} modules agree between plugin.json and code")

    # Compare with the names stored in git: macOS and Windows hide case mismatches, Linux does not.
    no_system = re.sub(r'asset::(?:system|user)\s*\([^)]*\)', " ", code)
    refs = set(re.findall(r'"(res/[^"\n%]+\.\w{2,4})"', no_system))
    refs |= set(re.findall(r'asset::plugin\s*\(\s*\w+\s*,\s*"([^"\n]+\.\w{2,4})"\s*\)', no_system))
    lower = {path.lower(): path for path in tracked}
    problems = 0
    for ref in sorted(refs):
        if ref in tracked:
            continue
        problems += 1
        if ref.lower() in lower:
            report("FAIL", f"asset case mismatch: code '{ref}', git '{lower[ref.lower()]}'")
        else:
            report("FAIL", f"asset '{ref}' is used in code but not committed to git")
    if refs and not problems:
        report("OK", f"{len(refs)} literal asset paths are committed with matching case")

    # Paths joined at run time: "res/" + name + "_Dark.svg". Only the fixed parts can be checked.
    joined = set(re.findall(r'"(res/[^"\n]*)"\s*\+\s*[\w.()]+(?:\s*\+\s*"([^"\n]*)")?', no_system))
    for start, end in sorted(joined):
        matches = [p for p in tracked if p.startswith(start) and p.endswith(end)]
        if not matches:
            report("FAIL", f"no committed file matches the run-time path '{start}...{end}'")
    if joined:
        report("WARN", f"{len(joined)} asset paths are joined at run time; the full names cannot be checked "
                       "here, so open every module in Rack and look for load errors in log.txt")
    elif not refs:
        report("WARN", "no asset paths found in code; check panels and fonts by hand")


def check_svg(root, tracked):
    with_text = []
    for path in tracked:
        full = os.path.join(root, path)
        if path.startswith("res/") and path.lower().endswith(".svg") and os.path.isfile(full):
            with open(full, encoding="utf-8", errors="ignore") as handle:
                if re.search(r"<(?:svg:)?text[\s>]", handle.read()):
                    with_text.append(path)
    if with_text:
        report("WARN", f"SVG files with live text, which Rack does not draw; convert to paths: {with_text[:8]}")


def check_git(root, tracked, before_push):
    if git(root, "ls-files", "--error-unmatch", "plugin.json") is None:
        report("FAIL", "plugin.json is not committed")
    prefix = git(root, "rev-parse", "--show-prefix")
    if prefix and prefix.strip():
        report("FAIL", "plugin.json must be at the root of the repository")
    if "Makefile" not in tracked:
        report("FAIL", "Makefile is missing or not committed")
    if not any(os.path.basename(p).upper().startswith(("LICENSE", "COPYING")) and "/" not in p for p in tracked):
        report("WARN", "no LICENSE file at the repository root")

    junk = sorted({p for p in tracked if JUNK & set(p.split("/"))})
    if junk:
        report("WARN", f"junk committed to git: {junk[:8]}")
    binaries = [p for p in tracked if os.path.splitext(p)[1].lower() in BINARY_EXT]
    if binaries:
        report("WARN", f"binaries committed to git: {binaries[:8]}")
    large = [p for p in tracked if os.path.isfile(os.path.join(root, p))
             and os.path.getsize(os.path.join(root, p)) > 1024 * 1024]
    if large:
        report("WARN", f"files over 1 MiB committed to git: {large[:8]}")

    submodules = git(root, "submodule", "status", "--recursive") or ""
    for line in submodules.splitlines():
        if line.startswith("-"):
            report("WARN", f"submodule not initialised: {line[1:].strip()}")
        elif line.startswith("+"):
            report("FAIL", f"submodule differs from the committed revision: {line[1:].strip()}")
    # A nested clone without a .gitmodules entry arrives empty on the build machine.
    declared = git(root, "config", "--file", ".gitmodules", "--get-regexp", r"\.path$") or ""
    declared_paths = {line.split(" ", 1)[1] for line in declared.splitlines() if " " in line}
    for line in (git(root, "ls-files", "-s") or "").splitlines():
        if line.startswith("160000") and line.split("\t", 1)[1] not in declared_paths:
            report("FAIL", f"nested repo '{line.split(chr(9), 1)[1]}' is not declared in .gitmodules")

    dirty = git(root, "status", "--porcelain", "--untracked-files=no")
    if dirty:
        report("FAIL", "uncommitted changes to tracked files; the hash would not include them")
    untracked = git(root, "ls-files", "--others", "--exclude-standard") or ""
    if untracked:
        report("WARN", f"untracked files, not part of the release: {untracked.splitlines()[:8]}")

    ignored = [p for p in (git(root, "ls-files", "--others", "--ignored", "--exclude-standard") or "").splitlines()
               if os.path.splitext(p)[1].lower() in SOURCE_EXT and not JUNK & set(p.split("/"))]
    if ignored:
        report("WARN", f"{len(ignored)} source or asset files are hidden by .gitignore and will be missing at VCV "
                       f"if the build needs them: {ignored[:5]}")

    head = (git(root, "rev-parse", "HEAD") or "").strip()
    remote_branches = git(root, "branch", "-r", "--contains", head) if head else None
    if remote_branches and remote_branches.strip():
        report("OK", "HEAD is on a remote branch (as of the last fetch/push)")
    elif before_push:
        report("SKIP", "HEAD is not pushed yet; run again without --before-push after pushing")
    else:
        report("FAIL", "HEAD is not on any remote branch: push first")
    return head


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("plugin_dir")
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--before-push", action="store_true")
    args = parser.parse_args()
    root = os.path.abspath(args.plugin_dir)
    try:
        with open(os.path.join(root, "plugin.json"), encoding="utf-8") as handle:
            manifest = json.load(handle)
    except (OSError, ValueError) as error:
        print(f"Cannot read plugin.json: {error}")
        return 2
    listing = git(root, "ls-files", "-z")
    if listing is None:
        print("Not a git repository.")
        return 2
    tracked = {path for path in listing.split("\0") if path}

    slugs = check_manifest(manifest)
    new_slugs = check_library(manifest, slugs, args.offline)
    check_naming(manifest, new_slugs)
    check_urls(manifest, args.offline, args.before_push)
    check_code(root, slugs, tracked)
    check_svg(root, tracked)
    head = check_git(root, tracked, args.before_push)

    print(f"\n{counts['FAIL']} FAIL, {counts['WARN']} WARN, {counts['SKIP']} SKIP")
    if counts["FAIL"]:
        print("Do not submit yet.")
        return 1
    print(f"Version: {manifest.get('version')}\nCommit:  {head}")
    print("This does not replace a clean build, a Rack test and static analysis.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
