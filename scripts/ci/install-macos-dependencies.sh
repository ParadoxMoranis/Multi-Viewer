#!/usr/bin/env bash
set -euo pipefail

# Bootstrap a native Apple Silicon macOS build environment on a GitHub Actions
# macos-15 runner or a compatible arm64 Mac.
if [[ $(uname -s) != Darwin || $(uname -m) != arm64 ]]; then
    printf 'This bootstrap supports native Apple Silicon macOS only.\n' >&2
    exit 1
fi

if ! command -v brew >/dev/null 2>&1; then
    printf 'Install Homebrew first: https://brew.sh/\n' >&2
    exit 1
fi

mode=${1:-build}
if [[ $mode != build && $mode != --runtime-only ]]; then
    printf 'Usage: %s [--runtime-only]\n' "$0" >&2
    exit 1
fi
if [[ $mode == build ]]; then
    brew install cmake ninja pkgconf mpv libzip dylibbundler
fi
brew install pandoc poppler ffmpeg texlive
brew install --cask font-noto-serif font-noto-serif-cjk-sc \
    font-noto-sans-cjk-sc font-noto-sans-mono-cjk-sc

if [[ $mode == build ]]; then
    # The Qt PDF extension is universal and separate from the base SDK.
    installer_env="$HOME/Library/Caches/native-study-workbench/aqt-venv"
    python3 -m venv "$installer_env"
    "$installer_env/bin/python" -m pip install aqtinstall==3.3.0
    "$installer_env/bin/python" -m aqt install-qt mac desktop 6.8.3 clang_64 -O "$HOME/Qt"
    "$installer_env/bin/python" -m aqt install-qt mac desktop 6.8.3 clang_64 --noarchives -m qtpdf -O "$HOME/Qt"
fi

printf 'Dependencies installed. Configure with: CMAKE_PREFIX_PATH="$HOME/Qt/6.8.3/macos"\n'
