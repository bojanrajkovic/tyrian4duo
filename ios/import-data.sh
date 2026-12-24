#!/bin/sh
# Unpacks a Tyrian 2000 data zip into ../data, which Xcode copies into the app.
# The engine opens data files by lowercase name; the DOS release ships uppercase.
set -eu

zip=${1:?usage: import-data.sh /path/to/tyrian2000.zip}
data=$(cd "$(dirname "$0")/.." && pwd)/data

mkdir -p "$data"
unzip -q -o -j "$zip" -x '*/*' '*.exe' '*.EXE' '*.pif' '*.OVL' -d "$data"

for f in "$data"/*; do
	lower=$(dirname "$f")/$(basename "$f" | tr '[:upper:]' '[:lower:]')
	# Two steps because the default macOS filesystem ignores case.
	[ "$f" = "$lower" ] || { mv "$f" "$f.tmp" && mv "$f.tmp" "$lower"; }
done

[ -f "$data/tyrian1.lvl" ] || { echo "error: $zip has no tyrian1.lvl at its top level" >&2; exit 1; }
echo "imported $(ls "$data" | wc -l | tr -d ' ') files into $data"
