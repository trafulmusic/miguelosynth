#!/usr/bin/env bash
# Downloads an archive, checks that it is the expected one and unpacks it. Runs on Linux, macOS and Windows (Git Bash).
# Usage: cmake/fetch-tool.sh <address> <SHA-256> <folder>
set -euo pipefail

address=$1 checksum=$2 folder=$3
archive=$(basename "$address")

cd "$folder"
curl --fail --location --silent --show-error --retry 5 --output "$archive" "$address"

if [[ $(cmake -E sha256sum "$archive") != "$checksum "* ]]; then
    echo "This is not the $archive we expected" >&2
    exit 1
fi

cmake -E tar xf "$archive"
