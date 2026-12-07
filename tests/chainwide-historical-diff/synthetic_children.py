#!/usr/bin/env python3
"""Synthetic history for the oracle lane's `new C()` replay (cases/syn_children,
cases/syn_children_direct).

  .evmvenv/bin/python synthetic_children.py

No historical case in the corpus creates children at RUNTIME with enough
replayable history (pm_negriskadapter creates one in its constructor), so this
builds one, the way selftest.py builds cases/selftest: a factory that creates
a child in its constructor and more during the replay, routes calls into them
(the child checks its caller), reads them back through views, and emits events
naming them. Both legs replay the same synthetic transactions; the EVM leg
(evm_leg.py) writes registry.json, calls.json, storage_layout.json and
evm_results.json. Then, on the system python:

  python3 oracle_case.py cases/syn_children_direct && python3 differ.py cases/syn_children_direct
  python3 oracle_case.py cases/syn_children_direct '{"child_box": true}'   # --child-programs-via-box
  python3 oracle_case.py cases/syn_children && python3 differ.py cases/syn_children
                                    # this.count() makes it --delegatable: outer mode, a delegate copy per call

Children fold to CH<n> on both legs (EVM CREATE ordinals, AVM creation order).
"""
from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from chd_common import CASES, ORACLE_SOLC, dump_json, replay_time_base, use_solc  # noqa: E402


SOURCE = """// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract Vault {
    address public owner;
    uint256 public total;
    mapping(address => uint256) public bal;
    event Deposited(address indexed who, uint256 amount, uint256 total);

    constructor(address o) { owner = o; }

    function deposit(address who, uint256 amount) external {
        require(msg.sender == owner, "not owner");
        require(amount > 0, "zero");
        bal[who] += amount;
        total += amount;
        emit Deposited(who, amount, total);
    }
}

contract VaultFactory {
    Vault public first;
    Vault[] public vaults;
    mapping(address => Vault) public vaultOf;
    uint256 public created;
    event Created(address indexed vault, address indexed who, uint256 index);
    event Routed(address indexed vault, address who, uint256 amount);

    constructor() {
        first = new Vault(address(this));
        vaults.push(first);
        created = 1;
    }

    function create(address who) external returns (address) {
        Vault v = new Vault(address(this));
        vaults.push(v);
        vaultOf[who] = v;
        created += 1;
        emit Created(address(v), who, vaults.length - 1);
        return address(v);
    }

    function deposit(uint256 index, address who, uint256 amount) external {
        Vault v = vaults[index];
        v.deposit(who, amount);
        emit Routed(address(v), who, amount);
    }

    function totalOf(uint256 index) external view returns (uint256) { return vaults[index].total(); }
    function balanceIn(uint256 index, address who) external view returns (uint256) { return vaults[index].bal(who); }
    function ownerOf(uint256 index) external view returns (address) { return vaults[index].owner(); }
    function count() public view returns (uint256) { return vaults.length; }
    function countViaThis() external view returns (uint256) { return this.count(); }
}
"""
# Without the external self-call the factory is an ordinary program (direct
# mode: the app under test is the oracle's 9001); `this.count()` makes it
# --delegatable by default (a real CALL through a delegate copy: outer mode).
VARIANTS = {
    "syn_children": SOURCE,
    "syn_children_direct": SOURCE.replace(
        "    function countViaThis() external view returns (uint256) { return this.count(); }\n", ""),
}

A1, A2, A3 = (f"0x{n:040x}" for n in (0xa11ce, 0xb0b, 0xca401))
CREATOR = "0x" + "c" * 40
# (sender, sig, args, historical status)
CALLS = [
    (CREATOR, "create(address)", [A1], True),
    (A1, "deposit(uint256,address,uint256)", [0, A1, 100], True),
    (A2, "deposit(uint256,address,uint256)", [1, A2, 50], True),
    (A2, "create(address)", [A2], True),
    (A2, "deposit(uint256,address,uint256)", [2, A2, 7], True),
    (A1, "deposit(uint256,address,uint256)", [1, A1, 0], False),     # child reverts: "zero"
    (A1, "deposit(uint256,address,uint256)", [5, A1, 1], False),     # no such child
    (A3, "create(address)", [A3], True),
    (A3, "deposit(uint256,address,uint256)", [3, A3, 9], True),
    (A1, "deposit(uint256,address,uint256)", [1, A3, 4], True),
    (A2, "countViaThis()", [], True),
    (A3, "totalOf(uint256)", [1], True),
    (A1, "balanceIn(uint256,address)", [2, A2], True),
    (A2, "ownerOf(uint256)", [3], True),
]


def build_case(tag: str) -> Path:
    import solcx
    from eth_abi import encode
    from eth_utils import function_signature_to_4byte_selector
    source = VARIANTS[tag]
    case_dir = CASES / tag
    case_dir.mkdir(parents=True, exist_ok=True)
    (case_dir / "prepared.sol").write_text(source)
    use_solc()
    out = solcx.compile_standard({
        "language": "Solidity",
        "sources": {"prepared.sol": {"content": source}},
        "settings": {"evmVersion": "paris", "outputSelection": {"*": {"*": ["abi"]}}}})
    abi = out["contracts"]["prepared.sol"]["VaultFactory"]["abi"]
    txns = []
    calls = [c for c in CALLS if c[1] != "countViaThis()" or "countViaThis" in source]
    for i, (sender, sig, args, ok) in enumerate(calls):
        types = [t for t in sig[sig.index("(") + 1:-1].split(",") if t]
        data = function_signature_to_4byte_selector(sig) + encode(types, args)
        txns.append({"hash": "0x" + f"{i + 1:064x}", "from": sender, "input": "0x" + data.hex(),
                     "value": 0, "hist_ok": ok, "ts": 1700000000 + 12 * i, "block": 1000 + i})
    dump_json(case_dir / "case.json", {
        "tag": tag, "host": "synthetic", "address": "0x" + "5" * 40,
        "name": "VaultFactory", "compiler_version": f"v{ORACLE_SOLC}",
        "creation": {"creator": CREATOR, "hash": "0x" + "f" * 64, "ts": 1699999988, "block": 999},
        "ctor_args_hex": "", "abi": abi, "txns": txns})
    return case_dir


def main() -> int:
    rc = 0
    for tag in VARIANTS:
        case_dir = build_case(tag)
        case = json.loads((case_dir / "case.json").read_text())
        base = replay_time_base(0, case["creation"]["ts"], case["txns"])
        opts = {"max_txns": len(case["txns"]), "snapshot_every": 5, "pin_time": True, "time_base": base}
        rc |= subprocess.run([sys.executable, str(HERE / "evm_leg.py"), str(case_dir),
                              json.dumps(opts)]).returncode
        print(f"[synthetic] {case_dir}: evm leg exit {rc}")
    return rc


if __name__ == "__main__":
    sys.exit(main())
