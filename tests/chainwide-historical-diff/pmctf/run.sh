#!/bin/bash
# run.sh [LIMIT] : the ConditionalTokens oracle replay end to end: both legs' programs, the EVM leg, the AVM leg on
# avm-prover's oracle, the diff (OUT/diff.json). Environment: PMCTF_OUT (outputs, default /tmp/pm-ctf/out),
# PMCTF_FIXTURE (fixture dir, default fixture), PUYA_SOL_COMPILER, AVM_PROVER_ROOT / AVM_ORACLE_BIN.
# Exit status: 0 when every frame and probe agrees between the legs.
set -u
cd "$(dirname "$0")"
LIMIT=${1:+--limit $1}
EP=../.evmvenv/bin/python
nice python3 build.py avm || exit 2
$EP build.py evm > /dev/null || exit 2
$EP evm_leg.py $LIMIT || exit 2
nice python3 oracle_leg.py $LIMIT || exit 2
python3 diff.py
