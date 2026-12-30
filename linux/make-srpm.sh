#!/bin/sh
# Make the source RPM of the last commit, with libs/fdk-aac in it.
#   linux/make-srpm.sh [tag] [directory]
# Without a tag the version is that of src/Version.cpp with the date and commit.
# Then: sudo dnf builddep dream.spec && rpmbuild --rebuild --nosignature rpm/*.src.rpm
set -eu
cd "$(dirname "$0")/.."

if [ -n "${1:-}" ]; then
    # 2.4.0pre1 as 2.4.0~pre1 so that 2.4.0 is newer; RPM allows no - in a version
    VERSION=$(echo "$1" | sed -E 's/^v//; s/[-~]?(alpha|beta|pre|rc)/~\1/; s/-/./g')
else
    VERSION=$(sed -nE 's/^const int dream_version_(major|minor|patch) = ([0-9]+);.*/\2/p' src/Version.cpp | paste -sd.)
    VERSION=$VERSION~$(git log -1 --date=format:%Y%m%d --format=git%cd.%h)
fi
OUT=${2:-rpm}
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)

if [ ! -e libs/fdk-aac/CMakeLists.txt ]; then
    echo "Run git submodule update --init libs/fdk-aac" >&2
    exit 1
fi
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
git archive --prefix="dream-$VERSION/" -o "$TMP/dream.tar" HEAD
git -C libs/fdk-aac archive --prefix="dream-$VERSION/libs/fdk-aac/" -o "$TMP/fdk.tar" HEAD
tar -Af "$TMP/dream.tar" "$TMP/fdk.tar"
gzip -n < "$TMP/dream.tar" > "$TMP/dream-$VERSION.tar.gz"
git show HEAD:dream.spec | sed "s/^Version:.*/Version:        $VERSION/" > "$TMP/dream.spec"

rpmbuild -bs --define "_sourcedir $TMP" --define "_srcrpmdir $OUT" "$TMP/dream.spec"
