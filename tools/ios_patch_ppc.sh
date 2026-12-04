#!/bin/bash
# The recompiled code declares each guest function as a weak alias of its implementation:
#   __attribute__((alias("__imp__sub_X"))) PPC_WEAK_FUNC(sub_X);
# Mach-O (Apple) has no aliases: the same weak symbol becomes a one-line wrapper that calls the implementation.
# Run on a CI copy of ppc/<kind>/ only (the generated sources stay as they are in the repository).
set -e
for d in "$@"; do
    for f in "$d"/ppc_recomp.*.cpp; do
        perl -pi -e 's/__attribute__\(\(alias\("(__imp__[A-Za-z0-9_]+)"\)\)\) PPC_WEAK_FUNC\(([A-Za-z0-9_]+)\);/extern "C" PPC_FUNC($1); PPC_WEAK_FUNC($2) { $1(ctx, base); }/' "$f"
    done
done
echo "patched: $(grep -c 'alias(' "$1"/ppc_recomp.*.cpp | awk -F: '{s+=$2} END {print s}') aliases left"
