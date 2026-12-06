#!/usr/bin/env bash
set -euo pipefail

repo_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
build_dir=${1:-"$repo_dir/build"}
output_dir=${2:-"$repo_dir/dist"}
version=${3:-$(awk '/^project\(/ {for(i=1;i<=NF;i++) if($i=="VERSION") {print $(i+1);exit}}' "$repo_dir/CMakeLists.txt")}
if [[ ! $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    printf 'Version must be a semantic release version (x.y.z).\n' >&2
    exit 1
fi
if [[ $(uname -s) != Linux || $(uname -m) != x86_64 ]]; then
    printf 'This release bundle currently targets Linux x86_64.\n' >&2
    exit 1
fi
build_dir=$(realpath "$build_dir")
mkdir -p -- "$output_dir"
output_dir=$(realpath "$output_dir")
bundle="native-study-workbench-${version}-linux-x86_64"
staging=$(mktemp -d)
trap 'rm -rf -- "$staging"' EXIT
prefix="$staging/$bundle"
cmake --install "$build_dir" --prefix "$prefix"
install -Dm644 "$repo_dir/README.md" "$prefix/share/doc/native-study-workbench/README.md"
install -Dm644 "$repo_dir/docs/RFC.md" "$prefix/share/doc/native-study-workbench/RFC.md"
install -Dm644 "$repo_dir/packaging/RUNTIME.txt" "$prefix/share/doc/native-study-workbench/RUNTIME.txt"
install -Dm644 "$repo_dir/packaging/native-study-workbench.desktop" "$prefix/share/applications/native-study-workbench.desktop"
install -Dm644 "$repo_dir/packaging/native-study-workbench.svg" "$prefix/share/icons/hicolor/scalable/apps/native-study-workbench.svg"
install -Dm755 "$repo_dir/packaging/install-user.sh" "$prefix/install-user.sh"
printf '%s\n' "$version" > "$prefix/VERSION"
ldd "$prefix/bin/study-workbench" | awk '{sub(/ \(0x[0-9a-fA-F]+\)$/, ""); print}' > "$prefix/share/doc/native-study-workbench/linked-libraries.txt"
if grep -Eqi 'not found|libQt6(WebEngine|WebView)|libwebkit|libcef|libelectron' "$prefix/share/doc/native-study-workbench/linked-libraries.txt"; then
    printf 'Invalid native runtime dependencies; refusing package creation.\n' >&2
    exit 1
fi
if command -v pacman >/dev/null; then
    pacman -Q qt6-base qt6-webengine qt6-svg mpv libzip pandoc-cli poppler ffmpeg \
        noto-fonts noto-fonts-cjk texlive-bin > "$prefix/share/doc/native-study-workbench/build-packages.txt"
fi
# Files are normalized and sorted. Re-running against the same build and SOURCE_DATE_EPOCH
# produces identical archives; the build itself still depends on the chosen toolchain.
epoch=${SOURCE_DATE_EPOCH:-$(git -c "safe.directory=$repo_dir" -C "$repo_dir" log -1 --format=%ct)}
archive="$output_dir/$bundle.tar.gz"
tar --sort=name --mtime="@$epoch" --owner=0 --group=0 --numeric-owner -C "$staging" -cf - "$bundle" | gzip -n > "$archive"
(cd "$output_dir" && sha256sum "$bundle.tar.gz" > "$bundle.tar.gz.sha256")
printf 'Created %s\n' "$archive"
