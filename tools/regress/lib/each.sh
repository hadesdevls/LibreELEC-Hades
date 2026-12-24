# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The mutants of a stage at the same time, each in a shell and a folder of its own, and what they say in the order of
# the loop. $REGRESS_EACH of them at once (as many as $REGRESS_JOBS without it); what each one builds has two processes.
# (a folder with a socket in it is named with $RG_EACH_N: the path of a socket has 108 bytes at most)
#   rg_each_start
#   for m in ...; do
#     rg_each_slot
#     ( ...; rg_item ... ) > "$RG_EACH_OUT" 2>&1 &
#   done
#   rg_each_end
RG_EACH_MOST=${REGRESS_EACH:-$RG_JOBS}

rg_each_start() {
  RG_EACH_DIR=$(mktemp -d "$RG_W/each.XXXXXX") || exit 1
  RG_EACH_N=0
}
rg_each_slot() {
  while [ "$(jobs -rp | wc -l)" -ge "$RG_EACH_MOST" ]; do wait -n; done
  RG_EACH_N=$((RG_EACH_N + 1))
  RG_EACH_OUT=$RG_EACH_DIR/$RG_EACH_N
}
rg_each_end() {
  local i
  wait
  for i in $(seq 1 "$RG_EACH_N"); do
    cat "$RG_EACH_DIR/$i"
    grep -a -q '^REGRESS-ITEM ' "$RG_EACH_DIR/$i" || rg_item "no-word-of-$i" FAILED "this turn of the loop ended without saying anything"
  done
  rg_rm "$RG_EACH_DIR"
}
