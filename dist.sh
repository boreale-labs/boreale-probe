#!/bin/sh
# The probe's manifest, out/boreale-probe.json, for the .nro files in out/ (one per
# console: make, make PLATFORM=switch2), in the shape of
# boreale-link's agent: version, the commits it was built from, its files.
# A build of one console lists that one; a release puts both in out/ first.
#
#   PROBE_VERSION=1.2.0 ./dist.sh        (after `make PROBE_VERSION=1.2.0`)
#
# COMMIT: the commit it was built from (the checkout's when unset). KIT_COMMIT
# and LINK_COMMIT: those of the two libraries (the submodules' pins when unset).
set -eu

cd "$(dirname "$0")"
: "${PROBE_VERSION:?PROBE_VERSION is the version the release carries (1.2.0)}"
COMMIT="${COMMIT:-$(git rev-parse HEAD 2>/dev/null || true)}"
pin() { git ls-tree HEAD "library/$1" 2>/dev/null | awk '{print $3}'; }
KIT="${KIT_COMMIT:-$(pin boreale-kit)}"
LINK="${LINK_COMMIT:-$(pin boreale-link)}"

FILES=
add() { # platform, file name
    [ -f "out/$2" ] || return 0
    sum=$(sha256sum "out/$2" | cut -d' ' -f1)
    size=$(wc -c < "out/$2" | tr -d ' ')
    FILES="${FILES:+$FILES,
}    { \"platform\": \"$1\", \"name\": \"$2\", \"size\": $size, \"sha256\": \"$sum\" }"
}
add switch boreale-probe.nro
add switch2 boreale-probe-switch2.nro
[ -n "$FILES" ] || { echo "dist.sh: no .nro in out: build the probe first (make)" >&2; exit 1; }

# Schema 1, as boreale-link.json: a key added keeps it (link, since the probe
# has its own repository).
cat > out/boreale-probe.json <<EOF
{
  "schema": 1,
  "name": "boreale-probe",
  "version": "$PROBE_VERSION",
  "kit": "$KIT",
  "link": "$LINK",
  "commit": "$COMMIT",
  "files": [
$FILES
  ]
}
EOF
ls -l out
