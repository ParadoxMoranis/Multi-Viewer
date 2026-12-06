#!/usr/bin/env bash
set -euo pipefail

repo_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
build_dir=${1:-"$repo_dir/build-ci"}
state_dir=$(mktemp -d)
trap 'rm -rf -- "$state_dir"' EXIT
export QT_QPA_PLATFORM=offscreen
export XDG_CONFIG_HOME="$state_dir/config"
export XDG_CACHE_HOME="$state_dir/cache"
export XDG_DATA_HOME="$state_dir/data"

cmake -S "$repo_dir" -B "$build_dir" -DCMAKE_BUILD_TYPE=Release
cmake --build "$build_dir" --parallel 2
ctest --test-dir "$build_dir" --output-on-failure
"$build_dir/study-workbench" --smoke "$repo_dir/tests/fixtures" \
    --video-preview --screenshot "$build_dir/native-smoke.png"

# Check library names, not addresses ("cef" alone also matches hex addresses).
linked=$(ldd "$build_dir/study-workbench")
if printf '%s\n' "$linked" | grep -Ei 'libQt6(WebEngine|WebView)|libwebkit|libcef|libelectron'; then
    printf 'Forbidden browser engine dependency detected.\n' >&2
    exit 1
fi
if printf '%s\n' "$linked" | grep -q 'not found'; then
    printf 'Unresolved native runtime library.\n' >&2
    exit 1
fi
printf 'Native tests, all-format smoke, screenshot and no-browser dependency audit passed.\n'
