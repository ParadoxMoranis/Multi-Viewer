#!/usr/bin/env bash
set -euo pipefail

# Used only by the disposable root-owned GitHub Actions Arch Linux container.
if [[ ${EUID} -ne 0 ]]; then
    printf 'Run this only as root inside the CI container. Local builds do not invoke sudo.\n' >&2
    exit 1
fi
pacman -Syu --noconfirm --needed \
    base-devel cmake ninja pkgconf git python \
    qt6-base qt6-svg qt6-webengine mpv libzip \
    pandoc-cli poppler ffmpeg noto-fonts noto-fonts-cjk \
    texlive-basic texlive-latex texlive-latexrecommended \
    texlive-latexextra texlive-fontsrecommended texlive-langchinese \
    texlive-langcjk texlive-xetex
