#!/bin/bash
# run.sh [LIMIT] : the Uniswap V2 oracle replay end to end — build both legs' programs, the EVM leg, the AVM leg on
# avm-prover's oracle, the diff (out/diff.json); then the flash-swap slice (fixture_flash: a successful
# uniswapV2Call repaid inside the call, on mainnet's reserves) with the same programs, into out/flash/, checked
# against mainnet too (expect.py). Environment: UNI_OUT (outputs, default univ2/out), UNI_FIXTURE (fixture dir,
# default fixture), UNI_FLASH (0 = skip the flash slice), UNI_CONTRACT_ROOTS (1 = contract roots through
# ReplayRouters; default 1 here), PUYA_SOL_COMPILER, AVM_PROVER_ROOT / AVM_ORACLE_BIN. Exit status: 0 when every
# compared root matches or reverts on both legs and every expect.json root matches mainnet.
set -u
cd "$(dirname "$0")"
LIMIT=${1:+--limit $1}
export UNI_CONTRACT_ROOTS=${UNI_CONTRACT_ROOTS:-1}
OUT=${UNI_OUT:-$PWD/out}
EP=../.evmvenv/bin/python
export UNI_OUT=$OUT
nice python3 build.py avm || exit 2
$EP build.py evm > /dev/null || exit 2

# legs NAME [LIMIT]: both legs, the diff and the mainnet check on $UNI_FIXTURE into $UNI_OUT
legs() {
    $EP evm_leg.py ${2:-} || return 2
    nice python3 oracle_leg.py ${2:-} || return 2
    python3 diff.py > /dev/null || return 2
    NAME=$1 python3 - <<'PY'
import json, os, pathlib, sys
cats = json.loads((pathlib.Path(os.environ["UNI_OUT"]) / "diff.json").read_text())["categories"]
bad = {k: n for k, n in cats.items() if k not in ("match", "both revert") and not k.startswith("skipped")}
print(f"{os.environ['NAME']}:", ", ".join(f"{k} {n}" for k, n in cats.items()), "::", "findings:", sum(bad.values()))
sys.exit(1 if bad else 0)
PY
    local st=$?
    # a fixture with expect.json (make_slice.py --expect): those roots against mainnet too
    python3 expect.py || st=1
    return $st
}

legs uniswap-v2 "$LIMIT"
st=$?
if [ "${UNI_FLASH:-1}" != 0 ] && [ "${UNI_FIXTURE:-fixture}" != fixture_flash ]; then
    mkdir -p "$OUT/flash"
    ln -sfn "$OUT/avm" "$OUT/flash/avm"
    ln -sfn "$OUT/evm" "$OUT/flash/evm"
    UNI_FIXTURE=fixture_flash UNI_OUT=$OUT/flash legs uniswap-v2-flash
    fs=$?
    [ $fs -gt $st ] && st=$fs
fi
exit $st
