#!/usr/bin/env bash
# Applies patches/ to the submodules in external/. Safe to run again.
set -euo pipefail
cd "$(dirname "$0")"

for patch in "$PWD"/patches/*.patch; do
    library=$(basename "$patch" .patch)
    if git -C "external/$library" apply --reverse --check "$patch" 2>/dev/null; then
        echo "$library: already patched"
    else
        git -C "external/$library" apply "$patch"
        echo "$library: patched"
    fi
done
