#!/usr/bin/env bash
# Builds the release archives and publishes them with the website. Nothing
# offered for download is a bare executable: the portable build, Setup and the
# source tree are only distributed inside ZIP files.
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
DOWNLOADS=website/downloads
rm -rf "$STAGE" "$RELEASE" "$DOWNLOADS"
mkdir -p "$STAGE/portable" "$STAGE/setup" "$STAGE/source" "$RELEASE" "$DOWNLOADS"

# Portable build: the executable with its readme, licence and change log.
cp dist/ZanBar.exe "$STAGE/portable/"
cp README.md LICENSE.md CHANGES.md FILE_ID.DIZ "$STAGE/portable/"

# Installer: the self-contained Setup with the readme and licence.
cp dist/ZanBar-Setup.exe "$STAGE/setup/"
cp README.md LICENSE.md "$STAGE/setup/"

# Source: the project, website included but without the published downloads.
cp -R src installer res tests "$STAGE/source/"
cp build.sh build.bat test.sh package.sh README.md CHANGES.md FILE_ID.DIZ LICENSE.md \
  "$STAGE/source/"
cp -R website "$STAGE/source/website"
rm -rf "$STAGE/source/website/downloads"

PORTABLE="$RELEASE/ZanBar-$VERSION-windows-x64-portable.zip"
SETUP="$RELEASE/ZanBar-$VERSION-windows-x64-setup.zip"
SOURCE="$RELEASE/ZanBar-$VERSION-source.zip"

archive() {
  local folder=$1 destination=$2
  powershell -NoProfile -Command \
    "Add-Type -AssemblyName System.IO.Compression.FileSystem; [IO.Compression.ZipFile]::CreateFromDirectory('build\\package\\$folder', 'dist\\release\\$destination')"
}

archive portable "ZanBar-$VERSION-windows-x64-portable.zip"
archive setup "ZanBar-$VERSION-windows-x64-setup.zip"
archive source "ZanBar-$VERSION-source.zip"

rm -rf "$STAGE"

# The website serves the same archives, so every download link resolves.
cp "$PORTABLE" "$SETUP" "$SOURCE" "$DOWNLOADS/"

shopt -s nullglob
for folder in "$RELEASE" "$DOWNLOADS"; do
  bare=("$folder"/*.exe)
  if [ ${#bare[@]} -ne 0 ]; then
    echo "[ZanBar] $folder contains a bare executable: ${bare[*]}" >&2
    exit 1
  fi
done

echo "[ZanBar] Release archives:"
ls -l "$RELEASE"
echo "[ZanBar] Published with the website:"
ls -l "$DOWNLOADS"
