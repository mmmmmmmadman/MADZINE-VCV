#!/bin/bash
# Usage: bash run_cppcheck.sh /path/to/plugin /path/to/Rack-SDK
# Flags follow the command shown in a real VCV Library static-analysis report (2026-09).
# Exit code: 0 = no findings, 1 = findings, 2 = could not run or could not analyse.
set -u
if [ $# -ne 2 ]; then echo "Usage: $0 PLUGIN_DIR RACK_SDK_DIR"; exit 2; fi
command -v cppcheck >/dev/null || { echo "cppcheck is not installed"; exit 2; }
SDK=$(cd "$2" && pwd) || exit 2
cd "$1" || exit 2
[ -d src ] || { echo "No src directory"; exit 2; }
[ -f "$SDK/include/rack.hpp" ] || { echo "Not a Rack SDK: $SDK"; exit 2; }
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

# -D__glew_h__ skips an OpenGL header that cppcheck 2.22 cannot parse. Without it cppcheck
# stops there and never reads the plugin, which looks like a clean result.
check() {
  cppcheck "$1" --std=c++11 --max-configs=1 --enable=warning \
    -I"$SDK/include" -I"$SDK/dep/include" \
    '-D__has_cpp_attribute(x)=0' '-D__has_attribute(x)=0' '-D__has_builtin(x)=0' \
    '-D__has_extension(x)=0' '-D__has_feature(x)=0' '-D__has_warning(x)=0' '-D__has_include(x)=0' \
    -D__BYTE_ORDER__=1234 -D__ORDER_LITTLE_ENDIAN__=1234 -D__ORDER_BIG_ENDIAN__=4321 \
    -D__linux__=1 -D__x86_64__=1 -D__GNUC__=13 -D__unix__=1 -D__glew_h__ -j 8 -q \
    --template='{file}:{line}: {severity}: {message} [{id}]' 2>&1
}

# Self-test: a file with a known mistake must be reported, or the result means nothing.
mkdir "$TMP/canary"
printf '#include <rack.hpp>\nint canary() { int a[4] = {0, 0, 0, 0}; return a[4]; }\n' > "$TMP/canary/canary.cpp"
if ! check "$TMP/canary" | grep -q 'arrayIndexOutOfBounds'; then
  echo "NOT ANALYSED: this cppcheck cannot read the Rack headers, so a clean result would be false."
  check "$TMP/canary" | head -5
  exit 2
fi

check src > "$TMP/out"
STATUS=$?
if [ $STATUS -ne 0 ]; then cat "$TMP/out"; echo "cppcheck failed (exit $STATUS)"; exit 2; fi

# These mean that a file was skipped, wherever the message points.
BROKEN=$(grep -E '\[(syntaxError|preprocessorErrorDirective|unknownMacro|internalAstError|internalError|cppcheckError)\]' "$TMP/out")
# Findings inside the SDK are not the plugin's.
FINDINGS=$(grep -E ': (error|warning): ' "$TMP/out" | grep -vF "$SDK/")
[ -n "$FINDINGS" ] && echo "$FINDINGS"
if [ -n "$BROKEN" ]; then
  echo "NOT FULLY ANALYSED. cppcheck stopped at:"; echo "$BROKEN"; exit 2
fi
[ -n "$FINDINGS" ] && exit 1
echo "No cppcheck findings in the plugin's own code (self-test passed)."
