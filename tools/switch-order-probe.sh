#!/bin/bash
# Same-turn switch order (M4-B1f base audit, docs/b1f-e8-design.md 3):
# tools/switch_order_probe.c runs two switches of one turn through the GC core
# (V15, V24 and V25) and prints the switch, entry-ability and weather order, for the
# compare with the Frontier test "GC switch order reference". Changes nothing.
set -euo pipefail
cd "$(dirname "$0")/.."
out=${TMPDIR:-/tmp}/gcx-switch-order-probe
rm -rf "$out"; mkdir -p "$out"
P="protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c"
B=""
for f in battle_core.c battle_effects.c battle_abilities.c battle_modifiers.c battle_field.c battle_items.c; do
    B="$B gamecube/battle/$f"
done
cc -std=c11 -O1 -w -Iprotocol -Igamecube/battle -Igamecube/presentation $P $B tools/switch_order_probe.c -o "$out/probe"
"$out/probe"
