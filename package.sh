#!/usr/bin/env bash
# Builds the release archives. Nothing in dist/release is a bare executable:
# the portable build and Setup are only distributed inside their ZIP files.
set -euo pipefail
cd "$(dirname "$0")"

VERSION=$(sed -n 's/.*kAppVersion\[\] = L"\([0-9.]*\)".*/\1/p' src/common.h)
if [ -z "$VERSION" ]; then
  echo "[ZanBar] Could not read kAppVersion from src/common.h." >&2
  exit 1
fi

for file in dist/ZanBar.exe dist/ZanBar-Setup.exe; do
  if [ ! -f "$file" ]; then
    echo "[ZanBar] $file is missing. Run ./build.sh or build.bat first." >&2
    exit 1
  fi
done

if ! command -v powershell >/dev/null 2>&1; then
  echo "[ZanBar] PowerShell is needed to create the ZIP archives." >&2
  exit 1
fi

STAGE=build/package
RELEASE=dist/release
rm -rf "$STAGE" "$RELEASE"
mkdir -p "$STAGE/portable" "$STAGE/setup" "$RELEASE"

cp dist/ZanBar.exe "$STAGE/portable/"
cp README.md LICENSE.md CHANGES.md FILE_ID.DIZ "$STAGE/portable/"

cp dist/ZanBar-Setup.exe "$STAGE/setup/"
cp README.md LICENSE.md "$STAGE/setup/"

PORTABLE="$RELEASE/ZanBar-$VERSION-windows-x64-portable.zip"
SETUP="$RELEASE/ZanBar-$VERSION-windows-x64-setup.zip"

powershell -NoProfile -Command \
  "Compress-Archive -Path 'build\\package\\portable\\*' -DestinationPath 'dist\\release\\ZanBar-$VERSION-windows-x64-portable.zip' -Force"
powershell -NoProfile -Command \
  "Compress-Archive -Path 'build\\package\\setup\\*' -DestinationPath 'dist\\release\\ZanBar-$VERSION-windows-x64-setup.zip' -Force"

rm -rf "$STAGE"

shopt -s nullglob
bare=("$RELEASE"/*.exe)
if [ ${#bare[@]} -ne 0 ]; then
  echo "[ZanBar] Release folder contains a bare executable: ${bare[*]}" >&2
  exit 1
fi

echo "[ZanBar] Release archives:"
ls -l "$RELEASE"
