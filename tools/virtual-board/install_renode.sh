#!/usr/bin/env bash
# Renode（MIT ライセンス）の決まった版を入れる。すでにあれば何もしない（Linux x86_64 / WSL2）
set -euo pipefail

VERSION=1.17.1
SHA256=ac94177678f0ad8f76f0a95bb1b8ad666b448d9a71545b1a06c80b3a847f8d9c
DEST=${RENODE_HOME:-$HOME/.local/opt/renode-$VERSION}

if [ -x "$DEST/renode" ]; then
    echo "Renode: $DEST"
    exit 0
fi
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
curl -fsSL --retry 3 -o "$work/renode.tar.gz" \
    "https://github.com/renode/renode/releases/download/v$VERSION/renode-$VERSION.linux-portable.tar.gz"
echo "$SHA256  $work/renode.tar.gz" | sha256sum -c -
mkdir -p "$DEST"
tar -xzf "$work/renode.tar.gz" -C "$DEST" --strip-components=1
echo "Renode: $DEST"
