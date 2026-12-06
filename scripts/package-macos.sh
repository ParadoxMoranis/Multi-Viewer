#!/usr/bin/env bash
set -euo pipefail
repo_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
build_dir=${1:-"$repo_dir/build"}
output_dir=${2:-"$repo_dir/dist"}
version=${3:-$(awk '/^project\(/ {for(i=1;i<=NF;i++) if($i=="VERSION") {print $(i+1);exit}}' "$repo_dir/CMakeLists.txt")}
qt_dir=${QT_ROOT_DIR:-"$HOME/Qt/6.8.3/macos"}
if [[ $(uname -s) != Darwin || $(uname -m) != arm64 ]]; then
    printf 'Create the macOS arm64 release on a native Apple Silicon Mac.\n' >&2
    exit 1
fi
if [[ ! $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    printf 'Version must be a semantic release version (x.y.z).\n' >&2
    exit 1
fi
if [[ ! -d "$build_dir" ]]; then
    printf 'Build directory does not exist: %s\n' "$build_dir" >&2
    exit 1
fi
build_dir=$(cd "$build_dir" && pwd)
if [[ ! -f "$build_dir/CMakeCache.txt" ]]; then
    printf 'Build directory is not a configured CMake build: %s\n' "$build_dir" >&2
    exit 1
fi
configured_prefix=$(grep -E '^CMAKE_PREFIX_PATH(:[^=]+)?=' "$build_dir/CMakeCache.txt" | head -n1 | cut -d= -f2-)
if [[ -n $configured_prefix && -d $configured_prefix ]]; then
    qt_dir=$configured_prefix
fi
if [[ ! -x "$qt_dir/bin/macdeployqt" ]]; then
    printf 'Qt macdeployqt not found; set QT_ROOT_DIR to the Qt SDK prefix.\n' >&2
    exit 1
fi
mkdir -p "$output_dir"
output_dir=$(cd "$output_dir" && pwd)
bundle="native-study-workbench-${version}-macos-arm64"
staging=$(mktemp -d)
trap 'rm -rf -- "$staging"' EXIT
prefix="$staging/$bundle"
cmake --install "$build_dir" --prefix "$prefix"
app="$prefix/study-workbench.app"
executable="$app/Contents/MacOS/study-workbench"
if [[ ! -x "$executable" ]]; then
    printf 'CMake did not install study-workbench.app at the package root.\n' >&2
    exit 1
fi
lipo "$executable" -verify_arch arm64

# Bundle non-Qt dylibs (libmpv, FFmpeg codecs, libzip and their actual dependency closure).
dylibbundler -b -cd -ns -x "$executable" \
    -d "$app/Contents/Frameworks/" -p '@executable_path/../Frameworks/' \
    -s "$(brew --prefix)/lib" -s "$qt_dir/lib" </dev/null
python3 - "$app" <<'PY'
import pathlib
import re
import subprocess
import sys

frameworks = pathlib.Path(sys.argv[1]) / 'Contents/Frameworks'
for binary in sorted(frameworks.glob('*.dylib')):
    loads = subprocess.check_output(['otool', '-L', str(binary)], text=True)
    for line in loads.splitlines()[1:]:
        dependency = line.strip().split(' (compatibility version ', 1)[0]
        prefix = '@executable_path/../Frameworks/'
        if dependency.startswith(prefix):
            name = pathlib.Path(dependency[len(prefix):]).name
            subprocess.run(['install_name_tool', '-change', dependency, '@loader_path/' + name, str(binary)], check=True)
    commands = subprocess.check_output(['otool', '-l', str(binary)], text=True).splitlines()
    paths = []
    for index, line in enumerate(commands):
        if line.strip() == 'cmd LC_RPATH':
            match = re.match(r'\s*path (.+) \(offset \d+\)$', commands[index + 2])
            if not match:
                raise SystemExit(f'Could not parse LC_RPATH in {binary}: {commands[index:index + 3]}')
            if match.group(1).rstrip('/') == '@executable_path/../Frameworks':
                paths.append(match.group(1))
    for path in paths:
        subprocess.run(['install_name_tool', '-delete_rpath', path, str(binary)], check=True)
PY
if [[ ! -f "$app/Contents/Frameworks/libmpv.2.dylib" ]]; then
    printf 'dylibbundler did not stage libmpv at the application Frameworks root.\n' >&2
    exit 1
fi
rm -rf "$app/Contents/PlugIns/sqldrivers"
mkdir -p "$app/Contents/PlugIns/sqldrivers" "$app/Contents/PlugIns/platforms"
cp "$qt_dir/plugins/sqldrivers/libqsqlite.dylib" "$app/Contents/PlugIns/sqldrivers/"
cp "$qt_dir/plugins/platforms/libqcocoa.dylib" "$app/Contents/PlugIns/platforms/"
cp "$qt_dir/plugins/platforms/libqoffscreen.dylib" "$app/Contents/PlugIns/platforms/"
plugin_args=("-executable=$app/Contents/PlugIns/platforms/libqcocoa.dylib" "-executable=$app/Contents/PlugIns/platforms/libqoffscreen.dylib" "-executable=$app/Contents/PlugIns/sqldrivers/libqsqlite.dylib")
"$qt_dir/bin/macdeployqt" "$app" -always-overwrite -no-plugins "${plugin_args[@]}" -verbose=2
# dylibbundler rewrites dependency-specific rpaths to the shared bundle path.
# Retain one copy of that path per Mach-O, without changing Qt's other rpaths.
python3 - "$app" <<'PY'
import pathlib
import re
import subprocess
import sys

app = pathlib.Path(sys.argv[1])
framework_rpath = '@executable_path/../Frameworks/'
def rpaths(binary):
    lines = subprocess.check_output(['otool', '-l', str(binary)], text=True).splitlines()
    result = []
    for index, line in enumerate(lines):
        if line.strip() != 'cmd LC_RPATH':
            continue
        match = re.match(r'\s*path (.+) \(offset \d+\)$', lines[index + 2])
        if not match:
            raise SystemExit(f'Could not parse LC_RPATH in {binary}: {lines[index:index + 3]}')
        result.append(match.group(1))
    return result

for binary in sorted(path for path in app.rglob('*') if path.is_file() and not path.is_symlink()):
    if 'Mach-O' not in subprocess.check_output(['file', '-b', str(binary)], text=True):
        continue
    matching = [path for path in rpaths(binary) if path.rstrip('/') == framework_rpath.rstrip('/')]
    if binary == app / 'Contents/MacOS/study-workbench' and not matching:
        subprocess.run(['install_name_tool', '-add_rpath', framework_rpath, str(binary)], check=True)
        matching = [framework_rpath]
    for duplicate in matching[1:]:
        subprocess.run(['install_name_tool', '-delete_rpath', duplicate, str(binary)], check=True)

main = app / 'Contents/MacOS/study-workbench'
matching = [path for path in rpaths(main) if path.rstrip('/') == framework_rpath.rstrip('/')]
if len(matching) != 1:
    raise SystemExit(f'Expected one app Frameworks LC_RPATH after normalization: {rpaths(main)}')
PY
mkdir -p "$app/Contents/Resources/doc" "$prefix/licenses"
cp "$repo_dir/packaging/MACOS.txt" "$prefix/MACOS.txt"
cp "$repo_dir/packaging/MACOS.txt" "$app/Contents/Resources/doc/MACOS.txt"
cp "$repo_dir/README.md" "$app/Contents/Resources/doc/README.md"
cp "$repo_dir/docs/RFC.md" "$app/Contents/Resources/doc/RFC.md"
cp "$repo_dir/scripts/ci/install-macos-dependencies.sh" "$prefix/install-dependencies.sh"
printf '%s\n' "$version" > "$prefix/VERSION"
brew list --versions > "$prefix/build-packages.txt"
printf 'Qt SDK 6.8.3 macOS universal (arm64 application)\n' >> "$prefix/build-packages.txt"

# Retain the source formulae, source URLs and upstream notices shipped by the
# Homebrew kegs whose libraries are redistributed. Qt's installer license
# directory is copied when present, alongside explicit upstream license links.
while IFS= read -r formula; do
    [[ -n $formula ]] || continue
    keg=$(brew --prefix "$formula")
    mkdir -p "$prefix/licenses/$formula"
    if [[ -d "$keg/.brew" ]]; then
        cp -R "$keg/.brew" "$prefix/licenses/$formula/formula"
    fi
    while IFS= read -r -d '' notice; do
        relative=${notice#"$keg/"}
        mkdir -p "$prefix/licenses/$formula/$(dirname "$relative")"
        cp "$notice" "$prefix/licenses/$formula/$relative"
    done < <(find -L "$keg" -type f \( -iname 'license*' -o -iname 'copying*' \
        -o -iname 'copyright*' -o -iname 'notice*' \) -print0)
done < <({ printf '%s\n' mpv libzip; brew deps --installed mpv libzip; } | sort -u)
if [[ -d "$qt_dir/licenses" ]]; then
    cp -R "$qt_dir/licenses" "$prefix/licenses/Qt"
fi

# Audit every bundled Mach-O, including Qt plugins, not just the executable.
# Reject browser engines and any remaining absolute non-system dependency.
python3 - "$app" "$prefix/linked-libraries.txt" <<'PY'
import pathlib
import re
import subprocess
import sys

app = pathlib.Path(sys.argv[1]).resolve()
report = pathlib.Path(sys.argv[2])
forbidden = re.compile(r'QtWebEngine|QtWebView|QtWebKit|Chromium|Electron|libcef', re.I)
errors = []
with report.open('w') as stream:
    for path in sorted(app.rglob('*')):
        if not path.is_file() or path.is_symlink():
            continue
        kind = subprocess.check_output(['file', '-b', str(path)], text=True)
        if 'Mach-O' not in kind:
            continue
        subprocess.run(['lipo', str(path), '-verify_arch', 'arm64'], check=True)
        text = subprocess.check_output(['otool', '-L', str(path)], text=True)
        stream.write(text.replace(str(app), 'study-workbench.app'))
        if forbidden.search(str(path)) or forbidden.search(text):
            errors.append(f'browser runtime in {path.relative_to(app)}')
        for line in text.splitlines():
            if ' (compatibility version ' not in line:
                continue
            dep = line.strip().split(' (compatibility version ', 1)[0]
            if dep.startswith('/') and not dep.startswith(('/System/Library/', '/usr/lib/')):
                resolved = pathlib.Path(dep).resolve()
                if not resolved.is_relative_to(app):
                    errors.append(f'external library {dep} in {path.relative_to(app)}')
                elif not resolved.is_file():
                    errors.append(f'missing bundled library {dep} in {path.relative_to(app)}')
if errors:
    raise SystemExit('\n'.join(errors))
PY

# Ad-hoc signing makes the relocated arm64 code executable. This is not a
# Developer ID signature and does not claim Gatekeeper approval/notarization.
while IFS= read -r -d '' binary; do
    if file -b "$binary" | grep -q 'Mach-O'; then
        codesign --force --sign - "$binary"
    fi
done < <(find "$app/Contents" -type f -print0)
while IFS= read -r -d '' framework; do
    codesign --force --sign - "$framework"
done < <(find "$app/Contents" -depth -type d -name '*.framework' -print0)
codesign --force --sign - "$app"
codesign --verify --deep --strict --verbose=2 "$app"

# ditto preserves framework symlinks, executable modes and the .app structure.
archive="$output_dir/$bundle.zip"
ditto -c -k --sequesterRsrc --keepParent "$prefix" "$archive"
(cd "$output_dir" && shasum -a 256 "$bundle.zip" > "$bundle.zip.sha256")
printf 'Created %s\n' "$archive"
