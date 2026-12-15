#!/usr/bin/env bash
# Build the source package for a release and prove it from a clean extraction.
#
# Usage: bash tools/package.sh [git-ref]
#   git-ref defaults to HEAD. VERSION defaults to v1.0.0-software.
#
# The archive holds the tracked files of the ref, with that ref's commit date
# on every file, packed by gzip -n so two runs give the same bytes. The check
# extracts it into a temporary directory and runs the dev tests there.
set -euo pipefail

VERSION=${VERSION:-v1.0.0-software}
REF=${1:-HEAD}
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
cd "$ROOT"

if ! command -v git >/dev/null 2>&1; then
  echo "error: git not found" >&2
  exit 127
fi
if ! git rev-parse --verify --quiet "${REF}^{tree}" >/dev/null; then
  echo "error: ${REF} is not a git ref in this repository" >&2
  exit 1
fi

NAME="bldc-drive-${VERSION}"
OUT="dist/${NAME}.tar.gz"
mkdir -p dist

git archive --format=tar --prefix="${NAME}/" "$REF" | gzip -n -9 > "$OUT"
(
  cd dist
  sha256sum "${NAME}.tar.gz" > SHA256SUMS
)

BYTES=$(wc -c < "$OUT" | tr -d ' ')
FILES=$(git ls-tree -r --name-only "$REF" | wc -l | tr -d ' ')
SHA=$(sha256sum "$OUT" | awk '{print $1}')
echo "package: ${OUT}"
echo "files: ${FILES}"
echo "bytes: ${BYTES}"
echo "sha256: ${SHA}"

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
tar -xzf "$OUT" -C "$TMP"
SRC="${TMP}/${NAME}"
if [ ! -d "$SRC" ]; then
  echo "error: archive did not extract to ${NAME}/" >&2
  exit 1
fi

echo "check: configure, build and test the extracted package (dev)"
cmake --preset dev -S "$SRC" -B "$SRC/build/dev" >/dev/null
cmake --build "$SRC/build/dev" -j >/dev/null
ctest --test-dir "$SRC/build/dev" --output-on-failure
echo "verified: ${OUT}"
