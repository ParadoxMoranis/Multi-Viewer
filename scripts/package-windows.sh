#!/usr/bin/env bash
set -euo pipefail

repo_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
build_dir=${1:-"$repo_dir/build"}
output_dir=${2:-"$repo_dir/dist"}
version=${3:-$(awk '/^project\(/ {for(i=1;i<=NF;i++) if($i=="VERSION") {print $(i+1);exit}}' "$repo_dir/CMakeLists.txt")}
if [[ ${MSYSTEM:-} != UCRT64 || $(uname -m) != x86_64 ]]; then
    printf 'Run this packager from MSYS2 UCRT64 on Windows x64.\n' >&2
    exit 1
fi
if [[ ! $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    printf 'Version must be a semantic release version (x.y.z).\n' >&2
    exit 1
fi
for tool in cmake windeployqt objdump python sha256sum pacman cygpath; do
    command -v "$tool" >/dev/null || { printf 'Missing packaging tool: %s\n' "$tool" >&2; exit 1; }
done
build_dir=$(realpath "$build_dir")
mkdir -p -- "$output_dir"
output_dir=$(realpath "$output_dir")
bundle="native-study-workbench-${version}-windows-x86_64"
staging=$(mktemp -d)
trap 'rm -rf -- "$staging"' EXIT
prefix="$staging/$bundle"
cmake --install "$build_dir" --prefix "$(cygpath -m "$prefix")"
exe="$prefix/bin/study-workbench.exe"
[[ -f $exe ]] || { printf 'Installed executable not found: %s\n' "$exe" >&2; exit 1; }
qt_plugins="$MINGW_PREFIX/share/qt6/plugins"

# windeployqt handles the Qt modules. Copy only Widgets/SQL/image plugins;
# no QML, WebEngine, WebView, browser helper processes or unused SQL drivers.
windeployqt --release --no-translations --no-plugins --no-compiler-runtime \
    --no-system-d3d-compiler --no-opengl-sw "$(cygpath -m "$exe")"
declare -A used_packages=()
record_owner() {
    local package
    package=$(pacman -Qoq "$1")
    used_packages["$package"]=1
}
copy_plugin() {
    local relative=$1
    [[ -f $qt_plugins/$relative ]] || { printf 'Missing Qt plugin: %s\n' "$relative" >&2; exit 1; }
    mkdir -p -- "$prefix/bin/$(dirname "$relative")"
    cp -- "$qt_plugins/$relative" "$prefix/bin/$relative"
    record_owner "$qt_plugins/$relative"
}
copy_plugin platforms/qwindows.dll
copy_plugin platforms/qoffscreen.dll
copy_plugin sqldrivers/qsqlite.dll
for directory in imageformats iconengines styles; do
    if [[ -d $qt_plugins/$directory ]]; then
        while IFS= read -r -d '' plugin; do
            copy_plugin "$directory/$(basename "$plugin")"
        done < <(find "$qt_plugins/$directory" -maxdepth 1 -type f -iname '*.dll' -print0)
    fi
done
printf '[Paths]\nPrefix=.\nPlugins=.\n' > "$prefix/bin/qt.conf"

# Resolve every PE import recursively, including libmpv/FFmpeg, libzip,
# compiler runtimes and Qt plugin dependencies. Never copy Windows system DLLs.
declare -A available=() seen=()
while IFS= read -r -d '' dll; do
    name=$(basename "$dll")
    available["${name,,}"]=$dll
done < <(find "$MINGW_PREFIX/bin" -maxdepth 1 -type f -iname '*.dll' -print0)
queue=()
while IFS= read -r -d '' binary; do queue+=("$binary"); done \
    < <(find "$prefix/bin" -type f \( -iname '*.dll' -o -iname '*.exe' \) -print0)
system32=$(cygpath -u "${SYSTEMROOT:-C:\\Windows}/System32")
manifest="$prefix/linked-libraries.txt"
: > "$manifest"
for ((i=0; i<${#queue[@]}; ++i)); do
    binary=${queue[i]}
    name=$(basename "$binary")
    lower=${name,,}
    if [[ $lower =~ (qt6webengine|qt6webview|webkit|libcef|electron|msys-2\.0|cygwin1) ]]; then
        printf 'Forbidden non-native/browser runtime: %s\n' "$name" >&2
        exit 1
    fi
    [[ ${seen[$lower]:-} ]] && continue
    seen["$lower"]=1
    if [[ ${available[$lower]:-} ]]; then record_owner "${available[$lower]}"; fi
    imports=$(objdump -p "$binary" | awk '/DLL Name:/ {print $3}')
    while IFS= read -r dependency; do
        [[ -n $dependency ]] || continue
        dependency=${dependency%$'\r'}
        key=${dependency,,}
        printf '%s -> %s\n' "${binary#"$prefix/"}" "$dependency" >> "$manifest"
        if [[ $key =~ (qt6webengine|qt6webview|webkit|libcef|electron|msys-2\.0|cygwin1) ]]; then
            printf 'Forbidden PE import: %s -> %s\n' "$name" "$dependency" >&2
            exit 1
        fi
        if [[ ${available[$key]:-} ]]; then
            if [[ ! -f $prefix/bin/$dependency ]]; then
                cp -- "${available[$key]}" "$prefix/bin/$dependency"
            fi
            queue+=("$prefix/bin/$dependency")
        elif [[ $key == api-ms-win-* || $key == ext-ms-win-* || -f $system32/$dependency ]]; then
            : # OS-provided API sets and Windows libraries are not redistributables.
        else
            printf 'Unresolved PE import: %s -> %s\n' "$name" "$dependency" >&2
            exit 1
        fi
    done <<< "$imports"
done
LC_ALL=C sort -o "$manifest" "$manifest"

# Include the bootstrap rather than pretending that a multi-GB TeX distribution
# is portable. The launcher supplies the installed native toolchain to QProcess.
cp -- "$repo_dir/scripts/ci/install-windows-dependencies.ps1" "$prefix/setup-dependencies.ps1"
cp -- "$repo_dir/packaging/WINDOWS.txt" "$prefix/WINDOWS.txt"
cp -- "$repo_dir/README.md" "$prefix/README.md"
printf '%s\n' "$version" > "$prefix/VERSION"
cat > "$prefix/launch.cmd" <<'CMD'
@echo off
setlocal
if not defined WORKBENCH_MSYS2_ROOT set "WORKBENCH_MSYS2_ROOT=C:\msys64"
set "PATH=%~dp0bin;%LOCALAPPDATA%\NativeStudyWorkbench\tools\pandoc\3.14\pandoc-3.14;%WORKBENCH_MSYS2_ROOT%\ucrt64\bin;%PATH%"
for %%T in (pandoc.exe xelatex.exe pdftoppm.exe) do (
    where %%T >nul 2>nul
    if errorlevel 1 (
        echo Missing %%T. Follow WINDOWS.txt and run setup-dependencies.ps1 first.
        exit /b 1
    )
)
"%~dp0bin\study-workbench.exe" %*
exit /b %errorlevel%
CMD

# Record exact rolling-package versions and retain the bundled libraries' notices.
mapfile -t packages < <(printf '%s\n' "${!used_packages[@]}" | LC_ALL=C sort)
pacman -Q "${packages[@]}" > "$prefix/build-packages.txt"
mkdir -p "$prefix/licenses"
for package in "${packages[@]}"; do
    while IFS= read -r license; do
        [[ -f $license ]] || continue
        relative=${license#"$MINGW_PREFIX/share/licenses/"}
        mkdir -p -- "$prefix/licenses/$(dirname "$relative")"
        cp -- "$license" "$prefix/licenses/$relative"
    done < <(pacman -Ql "$package" | awk '$2 ~ /\/share\/licenses\// {print $2}')
done
# MSYS2 package recipes document corresponding sources and licensing terms.
printf '%s\n' 'https://github.com/msys2/MINGW-packages' \
    'https://mirror.msys2.org/mingw/sources/' > "$prefix/licenses/SOURCES.txt"

archive="$output_dir/$bundle.zip"
# Native Python uses Windows paths; sorted members and fixed timestamps avoid
# accidental dependence on temporary staging paths or package extraction time.
python - "$(cygpath -m "$staging")" "$bundle" "$(cygpath -m "$archive")" <<'PY'
import os
import pathlib
import sys
import time
import zipfile

root = pathlib.Path(sys.argv[1])
bundle = root / sys.argv[2]
epoch = max(315532800, int(os.environ.get('SOURCE_DATE_EPOCH', '315532800')))
stamp = time.gmtime(epoch)[:6]
with zipfile.ZipFile(sys.argv[3], 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
    for path in sorted(bundle.rglob('*')):
        if not path.is_file():
            continue
        info = zipfile.ZipInfo(path.relative_to(root).as_posix(), stamp)
        info.compress_type = zipfile.ZIP_DEFLATED
        info.create_system = 3
        info.external_attr = 0o100644 << 16
        with path.open('rb') as source, archive.open(info, 'w', force_zip64=True) as target:
            while block := source.read(1024 * 1024):
                target.write(block)
PY
(cd "$output_dir" && sha256sum "$bundle.zip" > "$bundle.zip.sha256")
printf 'Created %s\n' "$archive"
