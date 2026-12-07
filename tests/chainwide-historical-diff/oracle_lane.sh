#!/bin/bash
# Validation oracle lane: per-contract cases, the CCTP v1 and v2 joint lanes (EVM profile, first 300 roots each)
# and the Uniswap v2 replay (first 300 roots), on the current build/puya-sol. One process at a time.
# usage: oracle_lane.sh [tag] [step...]   steps: cases children cctp1 cctp2 univ2 (default: all)
# env: LANE_OUT (default /tmp/oracle-lane), AVM_PROVER_ROOT, AVM_ORACLE_BIN (default <prover root>/oracle/avmoracle),
#      EVM_PY (the EVM leg's venv python)
# Every step's executed opcode costs go to $LANE_OUT/costs-<tag>.txt, checked at the end against
# tests/sizes/opcode-costs.txt (tests/sizes/costs.py). Exits 1 when a step exits non-zero (the cost check counts only
# when every step ran).
HERE=$(cd "$(dirname "$0")" && pwd); R=$(cd "$HERE/../.." && pwd); TAG=${1:-run}; shift
STEPS=${*:-cases children cctp1 cctp2 univ2}
W=${LANE_OUT:-/tmp/oracle-lane}; mkdir -p "$W"
P=${AVM_PROVER_ROOT:-$R/avm-prover}
EP=${EVM_PY:-$R/tests/chainwide-historical-diff/.evmvenv/bin/python}
export PS_ROOT=$R; cd "$HERE" || exit 2
S=$W/status-oracle-$TAG.txt; : > "$S"
CO=$W/costs-$TAG.txt; : > "$CO"
export AVM_ORACLE_BIN=${AVM_ORACLE_BIN:-$P/oracle/avmoracle}
has() { [[ " $STEPS " == *" $1 "* ]]; }
FAILED=0; fail() { for code in "$@"; do [ "$code" = 0 ] || FAILED=1; done; }
# costs <kind> <file> <label>: that step's rows into $CO (only from a run that exited 0)
costs() { python3 "$R/tests/sizes/costs.py" extract "$@" >> "$CO" 2>> "$W/costs-errors-$TAG.log" \
  || echo "costs: no rows for $3 ($(tail -1 "$W/costs-errors-$TAG.log" | cut -c1-160))" >> "$S"; }

if has cases; then
  for c in selftest pol eul vanry permit2 usde cd_cctp_minter cd_cctp_messenger cd_cctp_transmitter \
           cd_pm_ctfexchange cd_pm_ctf; do
    rm -f "cases/$c/avm_results.json"
    timeout 1800 python3 oracle_case.py "cases/$c" > "$W/oracle-$c-$TAG.log" 2>&1; rc=$?
    [ $rc = 0 ] && costs case "cases/$c/avm_results.json" "case/$c"
    timeout 600 python3 differ.py "cases/$c" > "$W/differ-$c-$TAG.log" 2>&1; rd=$?
    fail $rc $rd
    echo "$c: oracle exit $rc, differ exit $rd :: $(tail -3 "$W/differ-$c-$TAG.log" | tr '\n' ' ' | cut -c1-240)" >> "$S"
  done
fi

# `new C()` children, child programs via box, --delegatable delegate copies and the delegatable ERC1967 proxy:
# oracle_case.py <case> <opts> then differ.py, one line per (case, opts) run (~2 min in all).
if has children; then
  while read -r c o; do
    l=$c-$(echo "$o" | tr -dc 'a-z_'); l=${l%-}
    rm -f "cases/$c/avm_results.json"
    timeout 1800 python3 oracle_case.py "cases/$c" "$o" > "$W/oracle-$l-$TAG.log" 2>&1; rc=$?
    [ $rc = 0 ] && costs case "cases/$c/avm_results.json" "children/$l"
    timeout 600 python3 differ.py "cases/$c" > "$W/differ-$l-$TAG.log" 2>&1; rd=$?
    fail $rc $rd
    echo "$c $o: oracle exit $rc, differ exit $rd :: $(grep -E 'deployed ' "$W/oracle-$l-$TAG.log" | cut -c1-110)" \
      ":: $(tail -1 "$W/differ-$l-$TAG.log" | cut -c1-80)" >> "$S"
  done <<'RUNS'
syn_children_direct {}
syn_children_direct {"child_box":true}
syn_children {}
zk_worldid_impl {"delegatable_proxy":true}
zk_privacypools_entry {"delegatable_proxy":true}
RUNS
fi

# joint <name> <config> <AVM-leg flags> <refresh command...>: AVM leg, EVM leg and three-way diff over the
# first 300 root calls.
joint() {
  local name=$1 config=$2 flags=$3; shift 3; local J=$W/joint-$name-$TAG cfg=(); mkdir -p "$J"
  [ -n "$config" ] && cfg=(--config "$config")
  timeout 1800 "$@" > "$J/refresh.log" 2>&1; local rf=$?
  timeout 1800 python3 oracle_cctp_historical.py cases "${cfg[@]}" --prover-root "$P" --limit 300 \
    --continue-after-divergence $flags --output "$J/avm.json" > "$J/avm.log" 2>&1
  local ra=$?
  [ $ra = 0 ] && costs cctp "$J/avm.json" "$name"
  timeout 1800 "$EP" cctp_evm_leg.py cases "${cfg[@]}" --limit 300 --output "$J/evm.json" > "$J/evm.log" 2>&1; local re=$?
  timeout 900 python3 cctp_joint_diff.py cases "${cfg[@]}" --avm "$J/avm.json" --evm "$J/evm.json" \
    --output "$J/diff.json" > "$J/diff.log" 2>&1; local rd=$?
  fail $rf $ra $re $rd
  echo "$name(300): refresh $rf, avm $ra, evm $re, diff $rd :: $(tail -1 "$J/avm.log" | cut -c1-90) ::" \
    "$(grep -E '^findings' "$J/diff.log")" >> "$S"
  rm -f "$J/avm.json" "$J/evm.json"
}
# v1: MessageTransmitter, TokenMessenger, TokenMinter + USDC stand-in (266 receiveMessage in the prefix).
has cctp1 && joint cctp_joint "" --convention-messages python3 refresh_cctp_artifacts.py
# v2: the same contracts' V2 releases, re-pointed by joint_config_v2.json.
has cctp2 && joint cctp2_joint joint_config_v2.json "" python3 build_v2_avm.py --address-config joint_config_v2.json

if has univ2; then
  # Factory + box-provisioned pairs + routers + ReplayRouters: first 300 roots (~8.5 min).
  U=$W/univ2-$TAG; rm -rf "$U"; mkdir -p "$U"
  UNI_OUT=$U timeout 1800 bash univ2/run.sh 300 > "$U.log" 2>&1; ru=$?
  fail $ru
  echo "univ2(300): exit $ru :: $(tail -1 "$U.log" | cut -c1-120)" >> "$S"
  [ -s "$U/avm.jsonl" ] && costs univ2 "$U/avm.jsonl" univ2
  [ -s "$U/flash/avm.jsonl" ] && costs univ2 "$U/flash/avm.jsonl" univ2-flash
  rm -rf "$U"
fi
python3 "$R/tests/sizes/costs.py" --check "$CO" > "$W/costs-check-$TAG.log" 2>&1; rk=$?
echo "costs: check exit $rk, $(grep -c . "$CO") calls :: $(tail -1 "$W/costs-check-$TAG.log" | cut -c1-120)" >> "$S"
[ "$STEPS" = "cases children cctp1 cctp2 univ2" ] && fail $rk
echo "ORACLE DONE" >> "$S"
exit $FAILED
