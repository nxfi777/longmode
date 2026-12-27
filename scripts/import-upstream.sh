#!/bin/bash
# Fetch the parts of a Virtual Aero Glass release that Longmode is built on, and nothing else.
#   scripts/import-upstream.sh TAG_OR_COMMIT DESTINATION
# The list is scripts/upstream-files.txt. To take over a newer release: check out the branch "upstream" of this repository,
# replace its files with the ones this script fetches, commit, and merge that branch into main.
set -euo pipefail
url=https://github.com/HongyuS/VirtualAeroGlassOnAppleSilicon.git
[ $# = 2 ] || { sed -n '2,5s/^# \{0,1\}//p' "$0"; exit 2; }
ref=$1 dest=$2 here=$(cd "$(dirname "$0")" && pwd)
[ ! -e "$dest" ] || [ -z "$(ls -A "$dest")" ] || { echo "$dest is not empty" >&2; exit 1; }
work=${LONGMODE_UPSTREAM_CLONE:-$(mktemp -d "${TMPDIR:-/tmp}/longmode-import.XXXXXX")}
[ -d "$work/.git" ] || git clone -q --filter=blob:none --no-checkout "$url" "$work"
git -C "$work" sparse-checkout set --no-cone --stdin < <(grep -vE '^(#|$)' "$here/upstream-files.txt")
git -C "$work" checkout -q --detach "$ref"
mkdir -p "$dest"
git -C "$work" checkout-index -a --prefix="$(cd "$dest" && pwd)/"
echo "$(git -C "$work" rev-parse HEAD) → $dest ($(find "$dest" -type f | wc -l | tr -d ' ') files)"
