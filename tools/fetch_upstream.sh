#!/usr/bin/env bash
# Fetches the pinned PS2Recomp revision into third_party/ and applies Engine/patches.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
source "$root/Engine/upstream.env"
dest="$root/third_party/PS2Recomp"
stamp="$PS2RECOMP_COMMIT $(cat "$root"/Engine/patches/*.patch | git hash-object --stdin)"

if [[ -f "$dest/.port-stamp" && "$(cat "$dest/.port-stamp")" == "$stamp" ]]; then
    echo "PS2Recomp sudah siap: $PS2RECOMP_COMMIT"
    exit 0
fi
if [[ -e "$dest" ]]; then
    echo "third_party/PS2Recomp ada tetapi versinya berbeda. Pindahkan atau hapus folder itu, lalu ulangi." >&2
    exit 1
fi
mkdir -p "$dest"
git -C "$dest" init -q
git -C "$dest" remote add origin "$PS2RECOMP_REPO"
git -C "$dest" fetch -q --depth 1 origin "$PS2RECOMP_COMMIT"
git -C "$dest" checkout -q FETCH_HEAD
for patch in "$root"/Engine/patches/*.patch; do
    git -C "$dest" apply --whitespace=nowarn "$patch"
done
echo "$stamp" > "$dest/.port-stamp"
echo "PS2Recomp siap: $PS2RECOMP_COMMIT"
