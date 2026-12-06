#!/usr/bin/env bash
set -euo pipefail
bundle_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
prefix=${1:-"$HOME/.local"}
if [[ ! -x "$bundle_dir/bin/study-workbench" ]]; then
    printf 'Run the installer from an extracted release bundle.\n' >&2
    exit 1
fi
install -Dm755 "$bundle_dir/bin/study-workbench" "$prefix/bin/study-workbench"
install -Dm644 "$bundle_dir/share/icons/hicolor/scalable/apps/native-study-workbench.svg" \
    "$prefix/share/icons/hicolor/scalable/apps/native-study-workbench.svg"
mkdir -p -- "$prefix/share/applications" "$prefix/share/doc/native-study-workbench"
# Desktop files do not expand ~ or $HOME. Quote the real executable path.
executable="$prefix/bin/study-workbench"
escaped=${executable//\\/\\\\}
escaped=${escaped//\"/\\\"}
escaped=${escaped//\$/\\\$}
escaped=${escaped//\`/\\\`}
escaped=${escaped//%/%%}
while IFS= read -r line; do
    case "$line" in
        Exec=*) printf 'Exec="%s" %%f\n' "$escaped" ;;
        *) printf '%s\n' "$line" ;;
    esac
done < "$bundle_dir/share/applications/native-study-workbench.desktop" \
    > "$prefix/share/applications/native-study-workbench.desktop"
cp -- "$bundle_dir/share/doc/native-study-workbench/"* "$prefix/share/doc/native-study-workbench/"
printf 'Installed to %s. See share/doc/native-study-workbench/RUNTIME.txt for system dependencies.\n' "$prefix"
