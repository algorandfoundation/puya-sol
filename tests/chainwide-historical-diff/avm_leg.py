#!/usr/bin/env python3
"""AVM leg — runs under the system python3 (algosdk + framework).

  python3 avm_leg.py <case_dir> '<json opts>'

Compiles cases/<tag>/prepared.sol with puya-sol, deploys it on LocalNet with
the real (registry-mapped) constructor args, funds one deterministic Algorand
account per historical sender, then replays calls.json in order with the
matching sender for each txn.

True multi-sender: framework's call() reads `localnet.account` at call time, so
each call swaps it to the mapped sender account (and restores after).

Writes avm_results.json into the case dir.
"""
from __future__ import annotations

import os
import base64
import json
import re
import shutil
import sys
import tempfile
import urllib.request
from pathlib import Path

from eth_abi import decode as evm_abi_decode, encode as evm_abi_encode

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[0] / "solidity-semantic-tests"))

from chd_common import (algo_sender_seed, arg_content20, codegen_args,
                        build_dep_tape_plans,
                        tape_script_chunks, canon_value,
                        dump_json, is_platform_limit, load_json,
                        probe_clock_target, replay_clock_targets, symbol)
from chd_storage import canonical_abi_type as _ctype

from algosdk import encoding
from algosdk.transaction import PaymentTxn, wait_for_confirmation
from nacl.signing import SigningKey

from framework import Harness
from framework.call import raw_call_fee_ceiling
from framework.localnet import LocalNet
from event_diff import decode_avm_log_bytes


class _Acct:
    """Minimal stand-in for algokit's account object (address/private_key are
    the only attributes framework.call reads)."""
    def __init__(self, address, private_key):
        self.address = address
        self.private_key = private_key
        self.signer = None


def ensure_app_funded(algod, dispenser, app_addr, min_spare=20_000_000,
                      add=200_000_000):
    """Top the app account up when its spendable margin runs low.

    Every mapping entry the contract writes becomes a box, and each box RAISES
    the app account's minimum balance. On long historical replays the MBR
    eventually exceeds the deploy-time funding and every subsequent txn fails
    with "balance N below min M" — which looks exactly like a mass miscompile
    in the diff (it produced 664 bogus 'divergences' on a 1200-txn PEPE run
    before this existed)."""
    try:
        info = algod.account_info(app_addr)
    except Exception:
        return False
    if info.get("amount", 0) - info.get("min-balance", 0) >= min_spare:
        return False
    sp = algod.suggested_params()
    txid = algod.send_transaction(
        PaymentTxn(dispenser.address, sp, app_addr, add).sign(dispenser.private_key))
    wait_for_confirmation(algod, txid, 6)
    return True


class BlockClock:
    """Drives LocalNet's block clock so this leg sees the same block.timestamp
    the EVM leg replayed at.

    Two algod dev-mode behaviours make this work; both were measured, and both
    are the opposite of the obvious guess:

      * `global LatestTimestamp` reports the PREVIOUS block's timestamp, not
        the one carrying the call — so reaching a target means sealing a block
        AT that instant and then calling.
      * once a timestamp offset has been set, dev mode stops consulting the
        real clock and computes each block as `previous + offset`. The clock
        is therefore RELATIVE, which is the only reason 2022 is reachable at
        all: the offset endpoint is uint64 and cannot express a jump backwards.

    Holding the offset at 0 between jumps is what keeps deploy, funding and
    top-up txns from drifting time underneath the replay.
    """

    def __init__(self, algod, dispenser, enabled=True):
        self.algod, self.dispenser, self.enabled = algod, dispenser, enabled
        self.cur, self.jumps = None, 0

    def _set_offset(self, n):
        # Raw urllib, not algod_request: algosdk decorates the URL and algod
        # answers 404 for the dev-mode route.
        url = f"{self.algod.algod_address.rstrip('/')}/v2/devmode/blocks/offset/{int(n)}"
        req = urllib.request.Request(
            url, method="POST", headers={"X-Algo-API-Token": self.algod.algod_token})
        urllib.request.urlopen(req, timeout=10).read()

    def _seal(self):
        sp = self.algod.suggested_params()
        txid = self.algod.send_transaction(
            PaymentTxn(self.dispenser.address, sp, self.dispenser.address, 0)
            .sign(self.dispenser.private_key))
        wait_for_confirmation(self.algod, txid, 6)

    def _read(self):
        st = self.algod.status()
        # A freshly reset devnet's round-zero block has no timestamp field.
        # Treat that genesis sentinel as time zero so the first explicit clock
        # anchor can be installed before any ordinary transaction adopts wall
        # time.
        return int(self.algod.block_info(st["last-round"])["block"].get("ts", 0))

    def advance_to(self, ts):
        """Make the next call observe exactly `ts`. Never moves time backwards
        (the historical window is in chain order, so deltas are non-negative;
        two txns in one block legitimately want the same instant)."""
        if not self.enabled or not ts:
            return
        if self.cur is None:
            self.cur = self._read()
        delta = int(ts) - self.cur
        if delta <= 0:
            return
        self._set_offset(delta)
        self._seal()
        self._set_offset(0)
        self.cur = int(ts)
        self.jumps += 1

    # NB: deliberately no restore-to-wall-clock. Jumping the chain forward at
    # the end of a case would ratchet it past the next case's window, forcing
    # every later replay onto a shifted epoch — which is what makes time-gated
    # constructors fail. The chain is left at this window's end instead, and
    # `algokit localnet reset` rewinds it to 0 when the drift stops paying.


def algo_account(i: int) -> _Acct:
    seed = algo_sender_seed(i)
    sk = SigningKey(seed)
    pub = bytes(sk.verify_key)
    priv_b64 = base64.b64encode(seed + pub).decode()
    return _Acct(encoding.encode_address(pub), priv_b64)


# ── xchain sender accounts (docs/src/content/docs/evm/, --xchain-template) ─────────
# Each sender index i becomes the LogicSig account OWNED by its historical
# 20-byte address: A(E) = sha512_256("Program" || template-with-E-spliced).
# msg.sender then equals the TRUE historical identity (the app call carries
# the owner claim in ApplicationArgs[2]), retiring the low-20-of-ed25519
# projection from the replay canon. CHD_NO_XCHAIN=1 restores ed25519 mode.
XCHAIN_PLACEHOLDER = bytes.fromhex("ee" * 20)
# The owner is spliced into this test template after assembly; keep its bytes fixed.
# Version 12: from 13 the node rejects LogicSigs whose hash is an Ed25519
# point, which a fixed template hits for about half of all owners.
XCHAIN_TOY_TEAL = ("#pragma version 12\npushbytes 0x"
                   + XCHAIN_PLACEHOLDER.hex() + "\npop\npushint 1\n")


def xchain_template(algod) -> bytes:
    tmpl = base64.b64decode(algod.compile(XCHAIN_TOY_TEAL)["result"])
    assert tmpl.count(XCHAIN_PLACEHOLDER) == 1
    return tmpl


def xchain_account(template: bytes, owner20: bytes) -> _Acct:
    import hashlib
    from algosdk.atomic_transaction_composer import LogicSigTransactionSigner
    from algosdk.transaction import LogicSigAccount
    program = template.replace(XCHAIN_PLACEHOLDER, owner20)
    address = encoding.encode_address(
        hashlib.new("sha512_256", b"Program" + program).digest())
    acct = _Acct(address, None)
    acct.lsig = LogicSigAccount(program)
    acct.signer = LogicSigTransactionSigner(acct.lsig)
    acct.xchain_owner = owner20
    return acct


def xchain_template_bytes() -> bytes:
    """XCHAIN_TOY_TEAL assembled by hand: version 12, `pushbytes <20-byte
    placeholder>`, `pop`, `pushint 1`. Byte-identical to algod's assembly
    (checked against the oracle's program_hash), so an algod-less backend
    derives the same A(E) and lands on the same compile-cache key."""
    return (bytes([12, 0x80, len(XCHAIN_PLACEHOLDER)]) + XCHAIN_PLACEHOLDER
            + bytes([0x48, 0x81, 0x01]))


def xchain_compile_args(template: bytes | None) -> list[str]:
    if template is None:
        return []
    return ["--xchain-template", template.hex(),
            "--xchain-placeholder", XCHAIN_PLACEHOLDER.hex()]


def mode_compile_args(opts) -> list[str] | None:
    """Storage-model / child-program flags shared by the main contract and deps."""
    if bool(opts.get("evm_memory")):
        raise RuntimeError(
            "universal EVM memory mode is unavailable; the compiler rejects "
            "--evm-memory-layout")
    return ["--child-programs-via-box"] if opts.get("child_box") else None


def main_compile_args(mode_args, xchain_args) -> list[str]:
    """The main contract's full flag set: mode flags, the EVM calldata ABI and
    the xchain sender template."""
    # These cases are fetched from deployed EVM contracts. Their public entry
    # boundary and typed cross-contract calls therefore use canonical Solidity
    # calldata; ARC4 remains the native transport only for harness-private
    # lifecycle methods and dependency tape loaders.
    main_args = list(mode_args or []) + ["--contract-abi", "evm"]
    return main_args + list(xchain_args)


def compile_case_contract(h, case_dir: Path, case, main_args):
    """Compile prepared.sol (or the multi-file manifest) the way the replay
    deploys it — shared by roots/dependencies and LocalNet/oracle backends."""
    from framework.compile import CompileError
    mf = case.get("multifile")
    source = case_dir / "prepared.sol"
    main_args = list(main_args or [])
    if "--codegen" not in main_args:
        main_args += codegen_args(case)
    options = {"extra_args": main_args}
    tmp_root = None
    if mf:
        # A throwaway copy of the fetched sources, removed below: compile_sol
        # leaves a caller's import tree alone.
        tmp_root = Path(tempfile.mkdtemp(prefix="chd_src_"))
        shutil.copytree(case_dir / "src", tmp_root, dirs_exist_ok=True)
        source = tmp_root / mf["main"]
        options.update(extra_sources=[tmp_root / r for r in mf["files"]],
                       extra_import_dir=tmp_root, extra_remappings=mf["remappings"])
    try:
        return h.compile(source, **options)
    except CompileError as error:
        # The short exception message only says "puya exited 2" for a backend
        # failure. Preserve the actual diagnostics in the replay phase log.
        print(error.stdout or "", file=sys.stdout)
        print(error.stderr or "", file=sys.stderr)
        raise
    finally:
        if tmp_root is not None:
            shutil.rmtree(tmp_root, ignore_errors=True)


def collect_compiler_events(artifacts) -> list:
    """Every ARC-56 event lowering across the compilation's artifacts."""
    compiler_events = []
    seen_compiler_events = set()
    for artifact in artifacts.by_contract.values():
        spec = load_json(artifact["arc56"])
        for event in spec.get("events") or []:
            key = (event.get("name"), tuple(
                (arg.get("name"), arg.get("type"))
                for arg in event.get("args") or []))
            if key not in seen_compiler_events:
                seen_compiler_events.add(key)
                compiler_events.append(event)
    return compiler_events


def evm_wire_value(value, spec):
    """Convert a resolved replay value to eth-abi's recursive shape."""
    typ = spec.get("type", "")
    m = re.match(r"^(.*)\[(\d*)\]$", typ)
    if m:
        elem = dict(spec)
        elem["type"] = m.group(1)
        return [evm_wire_value(item, elem) for item in (value or [])]
    if typ == "tuple":
        return tuple(evm_wire_value(item, component)
                     for item, component in zip(
                         value, spec.get("components") or []))
    if typ == "address":
        if isinstance(value, str):
            try:
                raw = encoding.decode_address(value)
            except Exception:
                raw = bytes.fromhex(value.removeprefix("0x"))
        else:
            raw = bytes(value)
        return raw[-20:]
    if typ.startswith("bytes"):
        return bytes(value)
    return value


def evm_selector(sig: str) -> bytes:
    from Crypto.Hash import keccak
    digest = keccak.new(digest_bits=256)
    digest.update(sig.encode())
    return digest.digest()[:4]


CHD_ERC1967_PROXY_SOURCE = """// SPDX-License-Identifier: MIT
pragma solidity >=0.7.0 <0.9.0;
contract ChdErc1967Proxy {
    constructor(address impl) payable {
        assembly {
            sstore(0x360894a13ba1a3210667c828492db98dca3e2076cc3735a920a3ca505d382bbc, impl)
        }
    }
    fallback() external payable {
        assembly {
            let impl := sload(0x360894a13ba1a3210667c828492db98dca3e2076cc3735a920a3ca505d382bbc)
            calldatacopy(0, 0, calldatasize())
            let ok := delegatecall(gas(), impl, 0, calldatasize(), 0, 0)
            returndatacopy(0, 0, returndatasize())
            switch ok
            case 0 { revert(0, returndatasize()) }
            default { return(0, returndatasize()) }
        }
    }
}
"""


def main():
    case_dir = Path(sys.argv[1]).resolve()
    opts = json.loads(sys.argv[2]) if len(sys.argv) > 2 else {}
    case = load_json(case_dir / "case.json")
    # A case's stored options (case.json "opts", e.g. {"child_box": true}) under the command line's.
    opts = {**(case.get("opts") or {}), **opts}
    reg = load_json(case_dir / "registry.json")
    cj = load_json(case_dir / "calls.json")
    meta, calls = cj["meta"], cj["calls"]
    ext_skips = set(int(k) for k in (opts.get("skips") or []))

    mut = {}
    for e in case["abi"]:
        if e.get("type") == "function":
            sig = e["name"] + "(" + ",".join(
                _ctype(i) for i in e["inputs"]) + ")"
            mut[sig] = e.get("stateMutability", "")

    ln = LocalNet()
    dispenser = ln.account
    h = Harness(ln, case_dir / "out_avm")

    # Anchor LocalNet BEFORE sender funding or dependency deployment. In dev
    # mode, the first ordinary transaction otherwise adopts wall time and can
    # outrun a requested historical/shifted base before BlockClock is created.
    # The EVM leg records the target constructor's actual deployment timestamp,
    # so both main constructors observe the same instant as well.
    clock = BlockClock(ln.algod, dispenser,
                       enabled=bool(opts.get("pin_time", True)))
    time_base = int(opts.get("time_base") or 0)
    deployment_time = int(opts.get("deployment_time") or time_base)
    clock.advance_to(deployment_time)
    clock_by_index = replay_clock_targets(calls, time_base)

    # ── deterministic sender accounts, funded from the dispenser ──────────
    use_xchain = not os.environ.get("CHD_NO_XCHAIN")
    _idx_owner = {}
    for _a, _i in (reg.get("senders") or {}).items():
        _idx_owner[_i] = bytes.fromhex(_a[2:])
    for _a, _i in (reg.get("args") or {}).items():
        _idx_owner.setdefault(_i, bytes.fromhex(_a[2:]))
    _xtmpl = xchain_template(ln.algod) if use_xchain else None

    def sender_account(i: int) -> _Acct:
        if not use_xchain:
            return algo_account(i)
        return xchain_account(_xtmpl, _idx_owner.get(i) or arg_content20(i))

    accts = {i: sender_account(i) for i in reg["senders"].values()}
    # ARG-SYMBOL senders: a contract that only ever appears as an argument
    # (the curator Safe behind morpho's internal setAdmin/setFlowCaps) still
    # SENDS internal calls. accts.get(sym, dispenser) silently degraded those
    # to the dispenser while the tape translation used the arg-content form —
    # the owner()==msg.sender compare could never pass. Materialise a real
    # account for every sender symbol, whatever registry class it came from.
    for _c in calls:
        _sm0 = (_c.get("sender") or {}).get("__addr__")
        if isinstance(_sm0, int) and _sm0 not in accts:
            accts[_sm0] = sender_account(_sm0)
    used = {c["sender"]["__addr__"] for c in calls
            if c.get("sender") and isinstance(c["sender"].get("__addr__"), int)}
    algod = ln.algod
    # LocalNet mines a block PER TXN, so a once-fetched suggested_params goes
    # stale after ~1000 payments ("txn dead: round X outside of Y--Z") — which
    # broke every deep replay with >1000 senders. Refresh periodically.
    # Fee float PLUS the scaled value this sender pays out across the window.
    # calls.json carries the amount already scaled (chd_common.scale_value), so
    # both legs move the same number. Size the float from the framework's real
    # worst-case raw-call retry group. A fixed float made clean runs fail after
    # enough calls while repeated runs passed because deterministic senders
    # retained funding from earlier runs.
    owed = {}
    fee_float = {}
    for c in calls:
        v = int(c.get("value") or 0)
        m = (c.get("sender") or {}).get("__addr__")
        if isinstance(m, int):
            if v:
                owed[m] = owed.get(m, 0) + v
            if not c.get("skip") and c.get("i") not in ext_skips:
                fee_float[m] = fee_float.get(m, 0) + raw_call_fee_ceiling(
                    extra_fee=20_000, payment_wei=v)
    sp = algod.suggested_params()
    last, sent = None, 0
    for i, a in accts.items():
        if i not in used:
            continue
        if sent and sent % 200 == 0:
            sp = algod.suggested_params()
        txn = PaymentTxn(dispenser.address, sp, a.address,
                         5_000_000 + fee_float.get(i, 0) + owed.get(i, 0))
        last = algod.send_transaction(txn.sign(dispenser.private_key))
        sent += 1
    if last:
        wait_for_confirmation(algod, last, 8)
    print(f"[avm] funded {len(used)} sender account(s)")

    dep_local = {}                # hist addr → AVM app-id address form

    # ── marker → AVM concrete value ───────────────────────────────────────
    def concrete_addr(m):
        if m == "Z":
            return encoding.encode_address(bytes(32))
        if m == "C":
            return dispenser.address
        if isinstance(m, int) and m in accts:
            owner = getattr(accts[m], "xchain_owner", None)
            if owner is not None:
                return encoding.encode_address(bytes(12) + owner)
            return accts[m].address
        if isinstance(m, int):
            return encoding.encode_address(bytes(12) + arg_content20(m))
        return encoding.encode_address(bytes(32))

    def resolve(v):
        if isinstance(v, dict) and set(v) == {"__dep__"}:
            return dep_local[v["__dep__"]]
        if isinstance(v, dict) and set(v) == {"__addr__"}:
            return concrete_addr(v["__addr__"])
        if isinstance(v, dict) and set(v) == {"__b__"}:
            return bytes.fromhex(v["__b__"])
        if isinstance(v, list):
            return [resolve(x) for x in v]
        return v

    # ── constructor DEPENDENCIES: deploy each (children-first order from the
    # EVM leg's meta) and map its historical address to the app-id address
    # form (bzero(24) ++ itob(app_id)) — the puya-sol cross-contract calling
    # convention, so the main ctor's inner txns reach the local dep.
    _mode_args = mode_compile_args(opts)
    _xchain_args = xchain_compile_args(_xtmpl if use_xchain else None)
    _main_args = main_compile_args(_mode_args, _xchain_args)
    # A dep that must ROUTE a call has to be built with its CALLER's wire ABI.
    # Deps were compiled with the mode flags only, so their routers dispatched
    # ARC-4 method selectors while the contract under test called them with EVM
    # 4-byte ones: no route matched, the stub's catch-all fallback answered with
    # its own address, and the caller's bool decode failed ("invalid EVM ABI
    # bool") -- 278 status divergences on cctp_messenger's AVM leg alone, purely
    # a build-flag mismatch.
    #
    # But ONLY for deps with no answer tape. A TAPE-DRIVEN dep is meant to be
    # answered from its `__fallback`, which is where an unmatched selector lands
    # either way, so its router ABI is irrelevant -- and building it EVM-side
    # would strip the ARC-4 configs the harness needs to LOAD that tape
    # (`__load`/`__seek` survive as ARC-4 routes only in the default profile;
    # under --contract-abi evm a dep exposes no ARC-4 route at all — its
    # lifecycle routes are EVM routes — which broke every one of Aave's 18
    # deps with "method not found in app_spec").
    _tape_path = case_dir / "dep_tape.json"
    _taped_deps = {a.lower() for a in
                   (((load_json(_tape_path) or {}).get("tapes") or {})
                    if _tape_path.exists() else {})}
    dep_apps = []
    dep_app_byaddr = {}
    for dspec in meta.get("dep_ctors") or []:
        dep_dir = case_dir / dspec["dir"]
        try:
            _abi_args = (_mode_args
                         if dspec["addr"].lower() in _taped_deps
                         else list(_mode_args or []) + ["--contract-abi", "evm"]
                         + _xchain_args)
            _fb = case_dir / dspec["dir"] / "stub_fallback.sol"
            if dspec["addr"].lower() in _taped_deps and _fb.exists():
                # Recorded answers are served only by the stand-in's
                # __load/__seek; a verified real source could never replay them.
                darts = h.compile(_fb, extra_args=_abi_args)
                dapp = h.deploy(darts, "StubERC20")
                print(f"[avm] dep {dspec.get('name')}: tape stand-in deployed")
            else:
                try:
                    darts = compile_case_contract(
                        h, dep_dir, load_json(dep_dir / "case.json"), _abi_args)
                    dapp = h.deploy(darts, dspec.get("name"),
                                    ctor_args=[resolve(m) for m in dspec["args"]] or None)
                except Exception:
                    if not _fb.exists():
                        raise
                    darts = h.compile(_fb, extra_args=_abi_args)
                    dapp = h.deploy(darts, "StubERC20")
                    print(f"[avm] dep {dspec.get('name')}: generic stand-in "
                          f"deployed instead (real dep failed on this leg)")
        except Exception as e:
            print(f"[avm] dep {dspec.get('name')}: {str(e)[:120]} — "
                  f"main ctor will fail as before")
            continue
        dep_local[dspec["addr"]] = encoding.encode_address(
            bytes(24) + dapp.app_id.to_bytes(8, "big"))
        dep_apps.append(dapp)
        ensure_app_funded(algod, dispenser, dapp.app_addr)
        print(f"[avm] dep {dspec.get('name')} app_id={dapp.app_id}")
        dep_app_byaddr[dspec["addr"].lower()] = dapp

    # TWO-PHASE tape load: all stubs exist now, so answers can be translated
    # into THIS leg's address space (historical 20-byte content → full 32-byte
    # local word: senders/creator become real accounts, args their content
    # form, deps the local stub address).
    _m20 = {}
    _sender_syms = {(_c.get("sender") or {}).get("__addr__") for _c in calls}
    for _a, _i in (reg.get("args") or {}).items():
        # symbols that SEND resolve to their real (signable) account — the
        # translated answer must equal what msg.sender will actually be
        _sa = accts.get(_i) if _i in _sender_syms else None
        _own = getattr(_sa, "xchain_owner", None) if _sa else None
        _m20[bytes.fromhex(_a[2:])] = (
            bytes(12) + _own if _own is not None
            else encoding.decode_address(_sa.address) if _sa
            else bytes(12) + arg_content20(_i))
    for _a, _i in (reg.get("senders") or {}).items():
        if _i in accts:
            _own2 = getattr(accts[_i], "xchain_owner", None)
            _m20[bytes.fromhex(_a[2:])] = (
                bytes(12) + _own2 if _own2 is not None
                else encoding.decode_address(accts[_i].address))
    if reg.get("creator"):
        _m20[bytes.fromhex(reg["creator"][2:])] = encoding.decode_address(
            dispenser.address)
    for _a, _loc in dep_local.items():
        _m20[bytes.fromhex(_a[2:])] = encoding.decode_address(_loc)
    dep_plans = build_dep_tape_plans(case_dir, set(), _m20, calls=calls)
    _dep_seek = {}
    for _a, _plan in dep_plans.items():
        _dapp = dep_app_byaddr.get(_a)
        if not _dapp or not _plan["answers"]:
            continue
        for _ws, _ls, _sels in tape_script_chunks(
                _plan["answers"], _plan["selectors"]):
            h.call(_dapp, "__load(bytes32[],uint256[],bytes32[])",
                   _ws, _ls, _sels,
                   extra_fee=10_000)
        print(f"[avm] dep tape loaded: {len(_plan['answers'])} answer(s) "
              f"@ {_a[:10]}…")
        import os as _os
        if _os.environ.get("CHD_TAPE_DEBUG"):
            print(f"[avm] tape-head {_a[:10]} app={_dapp.app_id} head="
                  + " | ".join(a.hex()[:48]
                               for a in _plan["answers"][:3]))
        _dep_seek[_a] = (_dapp, _plan["bounds"])

    # ── compile + deploy ──────────────────────────────────────────────────
    artifacts = compile_case_contract(h, case_dir, case, _main_args)
    compiler_events = collect_compiler_events(artifacts)

    proxy_runtime = bool((case.get("proxy") or {}).get("initializer"))
    if proxy_runtime:
        main_artifact = artifacts.by_contract.get(case["name"])
        main_arc56 = load_json(main_artifact["arc56"]) if main_artifact else {}
        methods = ((main_arc56.get("methods") or [])
                   if isinstance(main_arc56, dict) else [])
        _lifecycle = ((load_json(Path(main_artifact["arc56"]).parent / "artifact-manifest.json") or {})
                      .get("lifecycle") or {}).get(case["name"]) or {} if main_artifact else {}
        if not any(m.get("name") == "__postInit" for m in methods) and "__postInit" not in _lifecycle:
            raise RuntimeError(
                "proxy-runtime replay requires a deferred constructor; "
                "this implementation executed constructor storage during "
                "AppCreate and cannot be modelled safely")

    # Opcode-budget pool for __postInit. A real contract's constructor can be
    # far heavier than one txn's 700 opcodes — VANRY's costs 6292 and failed
    # with "dynamic cost budget exceeded", which surfaces as a deploy error and
    # reads like a miscompile. Each pooled txn adds 700; the pool shares the
    # 16-txn GROUP with the postInit call itself, so this cannot go much
    # higher (at 16 the composer rejects the group outright).
    app = h.deploy(artifacts, case["name"],
                   ctor_args=[resolve(m) for m in meta["ctor_args"]] or None,
                   postinit_budget_pool=12,
                   postinit_inner_txns=4 * len(dep_apps),
                   # proxy shape: the implementation is its own account, so its
                   # constructor runs (bakes immutables such as UUPS __self)
                   skip_postinit=proxy_runtime and not opts.get("delegatable_proxy"))
    print(f"[avm] deployed {case['name']} app_id={app.app_id}")
    ensure_app_funded(algod, dispenser, app.app_addr)     # headroom for box MBR

    # --delegatable proxy shape: mirror the EVM leg's ChdErc1967Proxy (same
    # source, Yul delegatecall) in front of the implementation, so every
    # replayed call runs the implementation as a delegate copy against the
    # PROXY's storage/escrow/msg context — what the chain actually had.
    if proxy_runtime and opts.get("delegatable_proxy"):
        _psrc_path = Path(tempfile.mkdtemp(prefix="chd_proxy_")) / "ChdErc1967Proxy.sol"
        _psrc_path.write_text(CHD_ERC1967_PROXY_SOURCE)
        _pa = h.compile(_psrc_path, extra_args=list(_main_args))
        impl_app = app
        app = h.deploy(_pa, "ChdErc1967Proxy", ctor_args=[encoding.encode_address(
            bytes(24) + impl_app.app_id.to_bytes(8, "big"))])
        ensure_app_funded(algod, dispenser, app.app_addr)
        print(f"[avm] ERC1967 proxy app_id={app.app_id} -> impl app_id={impl_app.app_id}")
    topups = 0

    def _call_evm(app_, sig, args, **call_opts):
        if proxy_runtime and opts.get("delegatable_proxy"):
            # a delegate hop is ~7 inner txns (copy create/delete, rekeys,
            # the call) plus the copy's own storage refs
            call_opts["extra_fee"] = max(int(call_opts.get("extra_fee") or 0), 40_000)
            call_opts.setdefault("budget_pool", 15)
        fn = meta["fns"].get(sig) or {"inputs": [], "outputs": []}
        inputs = fn.get("inputs") or []
        values = [evm_wire_value(value, spec)
                  for value, spec in zip(args, inputs)]
        body = evm_abi_encode([_ctype(spec) for spec in inputs], values)
        # An xchain sender's owner claim travels in the note, which the harness writes from ln.account.
        result = h.call_raw(
            app_, evm_selector(sig), extra_args=(body,), allow_revert=True, **call_opts)
        if result.reverted:
            return result
        result.abi_return = decode_evm_return(sig, meta["fns"].get(sig), result.logs)
        return result

    def invoke(sig, args, **call_opts):
        return _call_evm(app, sig, args, **call_opts)

    # inverse fold: 32-byte content hex → registry symbol
    # An application's identity has two value forms: its escrow account and
    # the compiler's contract value bzero24 ++ itob(id) (address(this), app
    # msg.sender). Both fold to the same symbol.
    inv = {encoding.decode_address(dispenser.address).hex(): symbol("C"),
           encoding.decode_address(app.app_addr).hex(): symbol("self"),
           (bytes(24) + int(app.app_id).to_bytes(8, "big")).hex(): symbol("self"),
           bytes(32).hex(): symbol("Z")}
    for i, a in accts.items():
        inv[encoding.decode_address(a.address).hex()] = symbol(i)
        _own3 = getattr(a, "xchain_owner", None)
        if _own3 is not None:
            inv[(bytes(12) + _own3).hex()] = symbol(i)
    for _a, i in reg["args"].items():
        inv[(bytes(12) + arg_content20(i)).hex()] = symbol(i)
    for _a, i in (reg.get("deps") or {}).items():
        if _a in dep_local:
            inv[encoding.decode_address(dep_local[_a]).hex()] = symbol(f"D{i}")
            # ESCROW form too: a stand-in's fallback answers `address()` from
            # assembly, which surfaces the dep's escrow — fold it to the same
            # dep symbol the EVM leg's local stub address folds to.
            if _a.lower() in dep_app_byaddr:
                inv[encoding.decode_address(
                    dep_app_byaddr[_a.lower()].app_addr).hex()] = symbol(f"D{i}")
                inv[(bytes(24) + int(dep_app_byaddr[_a.lower()].app_id).to_bytes(8, "big")).hex()] = symbol(f"D{i}")
    # `new C()` children: apps created by the MAIN app (its escrow is their
    # creator), in id order, pair with the EVM leg's deterministic CREATE
    # addresses keccak(rlp([main, nonce]))[12:] at the same ordinal (CH<n>).
    # Both value forms fold: contract-value (bzero24 ++ itob(id)) and escrow.
    try:
        from algosdk.logic import get_application_address as _appaddr
        _created = sorted(a["id"] for a in (
            algod.account_info(app.app_addr).get("created-apps") or []))
        for _n, _cid in enumerate(_created[:8]):
            inv.setdefault((bytes(24) + int(_cid).to_bytes(8, "big")).hex(),
                           symbol(f"CH{_n}"))
            inv.setdefault(encoding.decode_address(_appaddr(_cid)).hex(),
                           symbol(f"CH{_n}"))
    except Exception:
        pass
    # A Solidity `address` occupies 20 bytes of an EVM slot, so in
    # slot storage a 32-byte AVM account is stored TRUNCATED to its low
    # 20 bytes. Without these entries such a slot folds to a raw "?0x…" while
    # the EVM leg folds its own to a symbol, and the differ reports two
    # renderings of the SAME account as a divergence (staup `_owner`).
    for _k in list(inv):
        _trunc = (bytes(12) + bytes.fromhex(_k)[-20:]).hex()
        inv.setdefault(_trunc, inv[_k])

    def fold(v):
        if v is None:
            return None
        if isinstance(v, str) and v.startswith("0x"):
            hx = v[2:].lower()
        elif isinstance(v, (list, tuple, bytes, bytearray)):
            hx = bytes(v).hex()
        elif isinstance(v, str):
            try:
                hx = encoding.decode_address(v).hex()
            except Exception:
                return f"?{v}"
        else:
            return f"?{v}"
        if len(hx) == 40:
            hx = bytes(12).hex() + hx
        return inv.get(hx, f"?0x{hx}")

    ev_types = {e["name"]: e["inputs"] for e in case["abi"] if e.get("type") == "event"}

    def _canon_arg(v, sol_type):
        """Match the EVM leg's canonical form for one event argument.

        address -> registry symbol; bytesN/bytes -> "0x…" hex. algosdk decodes a
        `byte[32]` to a LIST OF INTS, which never equals the EVM leg's hex
        string even when the bytes are identical — that alone reported 4 bogus
        divergences on temple (OZ AccessControl role hashes)."""
        t = str(sol_type or "")
        if t == "address":
            return fold(v)
        if t.startswith("bytes"):
            if isinstance(v, (list, tuple)):
                return "0x" + bytes(v).hex()
            if isinstance(v, (bytes, bytearray)):
                return "0x" + bytes(v).hex()
            return v
        if isinstance(v, (list, tuple)):          # arrays/tuples: element-wise
            base = t[:t.rindex("[")] if t.endswith("]") and "[" in t else t
            return [_canon_arg(x, base) for x in v]
        return v

    def fold_events(raw_logs):
        """decode_avm_logs canonicalises addresses to 32-byte hex; re-fold those
        to registry symbols, and normalise bytesN, so both legs compare like
        for like."""
        got = decode_avm_log_bytes(
            raw_logs,
            [e for e in case["abi"] if e.get("type") == "event"],
            compiler_events)
        out = []
        for lg in got:
            ins = lg.get("inputs") or ev_types.get(lg["name"], [])
            args = [canon_value(v, i2.get("type", "uint256"), fold,
                                i2.get("components"))
                    for v, i2 in zip(lg["args"], ins)]
            out.append({"name": lg["name"], "args": args})
        return out

    # ── replay ────────────────────────────────────────────────────────────
    results, snapshots, platform_limits = {}, {}, {}
    snapshot_at = set(meta["snapshot_at"])
    block_ts, block_no = {}, {}
    active_dep_tapes = set()
    for c in calls:
        i = c["i"]
        if i % 25 == 0 and ensure_app_funded(algod, dispenser, app.app_addr):
            topups += 1
        if not c.get("skip") and i not in ext_skips:
            clock.advance_to(clock_by_index.get(i))
            if clock.cur is not None:
                block_ts[str(i)] = clock.cur
            # Round (chain height) at this txn: a contract storing block.number
            # writes each leg's own height; the differ absorbs that skew only
            # with the height at the writing txn on record. +1: the call lands
            # in the NEXT round after this status read.
            try:
                block_no[str(i)] = int(algod.status()["last-round"]) + 1
            except Exception:
                pass
            sig, args = c["sig"], [resolve(a) for a in c["args"]]
            is_view = mut.get(sig, "") in ("view", "pure")
            # Activate only this transaction's selector-bounded scripts. Clear
            # dependencies used by the previous transaction when necessary;
            # untouched stand-ins need no extra setup transaction.
            next_dep_tapes = {
                _a3 for _a3, (_, _bounds2) in _dep_seek.items()
                if i in _bounds2
            }
            for _a3 in active_dep_tapes | next_dep_tapes:
                _dapp2, _bounds2 = _dep_seek[_a3]
                start, end = _bounds2.get(i, (0, 0))
                try:
                    h.call(_dapp2, "__seek(uint256,uint256)", start, end,
                           extra_fee=10_000)
                    import os as _os
                    if _os.environ.get("CHD_TAPE_DEBUG") and i < 2 and end > start:
                        _idxr = h.call(_dapp2, "__idx()", extra_fee=10_000)
                        _endr = h.call(_dapp2, "__end()", extra_fee=10_000)
                        _selr = h.call(
                            _dapp2, "__selectors(uint256)", start,
                            extra_fee=10_000)
                        _lenr = h.call(
                            _dapp2, "__lens(uint256)", start,
                            extra_fee=10_000)
                        _selv = bytes(_selr.abi_return).hex()
                        print(f"[avm] TAPE-PROBE {_a3[:10]} app={_dapp2.app_id} "
                              f"i={i} idx={_idxr.abi_return} end={_endr.abi_return} "
                              f"selector={_selv[:8]} len={_lenr.abi_return}")
                        _raw = h.call_raw(
                            _dapp2, bytes(_selr.abi_return)[:4],
                            extra_fee=10_000, allow_revert=True)
                        print(f"[avm] TAPE-PROBE   raw-ok={not _raw.reverted} "
                              f"logs={[bytes(x).hex() for x in _raw.logs]}")
                        # The probe is a committed transaction. Restore the
                        # transaction-bounded cursor before the real call.
                        h.call(_dapp2, "__seek(uint256,uint256)", start, end,
                               extra_fee=10_000)
                except Exception as _se:
                    # A silently-lost seek can serve a stale answer range.
                    print(f"[avm] SEEK FAILED {_a3[:10]} i={i}: "
                          f"{str(_se)[:90]}")
            active_dep_tapes = next_dep_tapes
            prev = ln.account
            _sm = (c.get("sender") or {}).get("__addr__")
            ln.account = accts.get(_sm, dispenser) if isinstance(_sm, int) else dispenser
            try:
                # Fee headroom ALWAYS, not just when ctor deps exist: any
                # contract may issue inner txns (friendtech's buyShares sends
                # protocol+subject fees via .call{value} = 2 inner payments),
                # and without pooled fee the budget-pool retry group comes up
                # exactly the inner-txn fees short — the call then dies and the
                # recorded reason is whatever the FIRST unpopulated submit said
                # ("invalid Box reference"), which reads as a resource bug.
                dep_fee = {"extra_fee": 20_000}
                # Tape-serving inner calls read the STUB's page boxes, and the
                # 8-box-ref budget of a single txn is consumed by the target
                # app's own pages first. A missing box FAILS SOFT to zero:
                # __lens.length reads 0, the fallback answers
                # self-address, and morpho's guard reverts — the caps=[] probe
                # passed while every real setFlowCaps failed. Pool txns widen
                # the group's shared resource budget.
                if dep_plans:
                    # Historical dependency replay already requires a grouped
                    # call so its boxes/apps can be discovered.  Allocate the
                    # largest legal opcode pool up front: storage-heavy paths
                    # can perform many Keccaks before the first external call,
                    # and a small speculative pool makes success depend on a
                    # later resource-population retry.  call_raw trims this to
                    # leave room for the target and an optional msg.value
                    # payment, so this is generic across both call shapes.
                    dep_fee["budget_pool"] = 15
                # msg.value: framework prepends a payment to the app address.
                _v = int(c.get("value") or 0)
                if _v:
                    dep_fee["payment_wei"] = _v
                if is_view:
                    r = invoke(sig, args, simulate=True, **dep_fee)
                    if r.reverted:
                        results[i] = {"ok": False,
                                      "revert": str(getattr(r, "fail_message", ""))[:160]}
                    else:
                        results[i] = {"ok": True, "ret": _ret(r, meta, sig, fold),
                                      "logs": []}
                else:
                    r = invoke(sig, args, **dep_fee)
                    if getattr(r, "reverted", False):
                        reason = str(getattr(r, "fail_message", "")
                                     or getattr(r, "raw_response", ""))[:200]
                        results[i] = {"ok": False, "revert": reason}
                        if is_platform_limit(reason):
                            platform_limits[i] = reason
                        import os as _os
                        if _os.environ.get("CHD_TAPE_DEBUG") and "err op" in reason:
                            print(f"[avm] FAIL-PROBE i={i} sender={ln.account.address}")
                            for _av in (c.get("args") or []):
                                if isinstance(_av, dict) and set(_av) == {"__dep__"}:
                                    _ad4 = _av["__dep__"].lower()
                                    _pair = _dep_seek.get(_ad4)
                                    if not _pair:
                                        print(f"[avm] FAIL-PROBE   {_ad4[:10]}: NO TAPE/SEEK")
                                        continue
                                    _dapp4, _sk4 = _pair
                                    try:
                                        _rr = h.call(_dapp4, "__idx()", extra_fee=10_000)
                                        print(f"[avm] FAIL-PROBE   {_ad4[:10]} app="
                                              f"{_dapp4.app_id} idx={_rr.abi_return} "
                                              f"want={_sk4.get(i)}")
                                    except Exception as _pe:
                                        print(f"[avm] FAIL-PROBE   probe err: {str(_pe)[:80]}")
                    else:
                        results[i] = {"ok": True, "ret": _ret(r, meta, sig, fold),
                                      "logs": fold_events(r.logs) or []}
            except Exception as e:
                reason = str(e)[:200]
                results[i] = {"ok": False, "revert": reason}
                if is_platform_limit(reason):
                    platform_limits[i] = reason
                import os as _os
                if _os.environ.get("CHD_TAPE_DEBUG") and "err op" in reason:
                    # Catch the guard red-handed: the sender this txn ACTUALLY
                    # used, and each __dep__-arg stub's answer at its seeked
                    # cursor (the failed txn rolled its consumption back, so
                    # re-serving reads the same entry the guard saw).
                    print(f"[avm] FAIL-PROBE i={i} sender={ln.account.address}")
                    for _av in (c.get("args") or []):
                        if isinstance(_av, dict) and set(_av) == {"__dep__"}:
                            _ad4 = _av["__dep__"].lower()
                            _pair = _dep_seek.get(_ad4)
                            if not _pair:
                                print(f"[avm] FAIL-PROBE   {_ad4[:10]}: NO TAPE/SEEK")
                                continue
                            _dapp4, _sk4 = _pair
                            try:
                                _rr = h.call(_dapp4, "__idx()",
                                             simulate=True, extra_fee=10_000)
                                print(f"[avm] FAIL-PROBE   {_ad4[:10]} app="
                                      f"{_dapp4.app_id} idx={_rr.abi_return} "
                                      f"want={_sk4.get(i)}")
                            except Exception as _pe:
                                print(f"[avm] FAIL-PROBE   probe err: {str(_pe)[:80]}")
            finally:
                ln.account = prev
        if i in snapshot_at:
            snap = {}
            for g in meta["getters"]:
                try:
                    r = invoke(g["sig"], [], simulate=True)
                    if r.reverted:
                        snap[g["sig"]] = f"REVERT:{str(getattr(r,'fail_message',''))[:60]}"
                    else:
                        vs = r.abi_return
                        vs = list(vs) if len(g["outputs"]) > 1 else [vs]
                        snap[g["sig"]] = [
                            canon_value(v, o["type"], fold, o.get("components"))
                            for v, o in zip(vs, g["outputs"])]
                except Exception as e:
                    snap[g["sig"]] = f"ERROR:{str(e)[:60]}"
            snapshots[str(i)] = snap

    syms = {symbol("C"): encoding.decode_address(dispenser.address),
            symbol("Z"): bytes(32)}
    for _i, _a in accts.items():
        # xchain senders: keys/events carry the IDENTITY (owner) form.
        _own4 = getattr(_a, "xchain_owner", None)
        syms[symbol(_i)] = (bytes(12) + _own4 if _own4 is not None
                            else encoding.decode_address(_a.address))
    for _ad, _i in reg["args"].items():
        syms[symbol(_i)] = bytes(12) + arg_content20(_i)
    for _ad, _i in (reg.get("deps") or {}).items():
        if _ad in dep_local:
            syms[symbol(f"D{_i}")] = encoding.decode_address(dep_local[_ad])
    # `new C()` children (post-replay refresh — factory creates included):
    # contract-value form, ordinal-paired with EVM CREATE addresses (CH<n>).
    try:
        _created = sorted(a["id"] for a in (
            algod.account_info(app.app_addr).get("created-apps") or []))
        for _n, _cid in enumerate(_created[:8]):
            syms[symbol(f"CH{_n}")] = bytes(24) + int(_cid).to_bytes(8, "big")
    except Exception:
        pass
    # Same shared instant the EVM leg pins to. Each AVM probe is a real
    # transaction sealing its own block, so without this the phase answers at
    # whatever the last replayed entry left behind and every accruing view
    # drifts against the other leg.
    probe_time = probe_clock_target(clock_by_index)
    clock.advance_to(probe_time)
    probe_results = {}
    for probe_index, probe in enumerate(meta.get("probes") or []):
        try:
            source_txn = probe.get("source_txn")
            if source_txn is not None:
                next_dep_tapes = {
                    addr for addr, (_dep, bounds) in _dep_seek.items()
                    if int(source_txn) in bounds}
                for addr in active_dep_tapes | next_dep_tapes:
                    dep, bounds = _dep_seek[addr]
                    start, end = bounds.get(int(source_txn), (0, 0))
                    h.call(dep, "__seek(uint256,uint256)", start, end,
                           extra_fee=10_000)
                active_dep_tapes = next_dep_tapes
            result = invoke(
                probe["sig"], [resolve(value) for value in probe.get("args") or []],
                simulate=True)
            if result.reverted:
                probe_results[str(probe_index)] = {
                    "ok": False,
                    "revert": str(getattr(result, "fail_message", ""))[:160]}
            else:
                value = result.abi_return
                values = (list(value) if len(probe["outputs"]) > 1
                          else [value])
                probe_results[str(probe_index)] = {
                    "ok": True,
                    "ret": [canon_value(v, output["type"], fold,
                                        output.get("components"))
                            for v, output in zip(values, probe["outputs"])]}
        except Exception as exc:
            probe_results[str(probe_index)] = {
                "ok": False, "revert": str(exc)[:160]}

    peer_path = case_dir / "evm_results.json"
    peer_storage = (load_json(peer_path).get("storage") or {}) if peer_path.exists() else {}
    probe_keys = peer_storage.get("probe_key_evidence")
    # Storage IS solc's slot layout in boxes — read it exactly the way the EVM
    # leg reads py-evm state (chd_slot_reader).
    from chd_slot_reader import read_slot_map, read_slot_storage
    slot_layout = load_json(case_dir / "storage_layout.json")
    storage = read_slot_storage(
        read_slot_map(algod, app.app_id), slot_layout, syms, fold, calls,
        meta.get("fns") or {}, snapshots, meta.get("getters") or [], probe_keys,
        peer_storage.get("blind_slots") or {})
    if probe_keys is not None:
        storage["probe_key_evidence"] = probe_keys
    dump_json(case_dir / "avm_results.json",
              {"results": {str(k): v for k, v in results.items()},
               "snapshots": snapshots,
               "probes": probe_results,
               "storage": storage,
               "platform_limits": {str(k): v for k, v in platform_limits.items()},
               "block_ts": block_ts,
               "block_no": block_no,
               "probe_time": probe_time,
               "app_id": app.app_id})
    n = len(results)
    n_ok = sum(1 for r in results.values() if r["ok"])
    print(f"[avm] replayed {n} txns ({n_ok} ok, {n-n_ok} reverted, "
          f"{len(platform_limits)} platform-limit, {topups} app top-up(s), "
          f"{clock.jumps} clock jump(s))")


def decode_evm_return(sig, fn, logs):
    """Decode an accepted EVM-wire call; only explicit ABI void may omit a log.

    The entry router deliberately emits no return record for normal void
    functions, so absence of a payload is not itself a rejection. Callers must
    establish VM acceptance first; missing metadata must never imply void.
    """
    if not isinstance(fn, dict) or not isinstance(fn.get("outputs"), list):
        raise ValueError(f"EVM entry {sig} has no declared ABI outputs")
    outputs = fn["outputs"]
    magic = bytes.fromhex("151f7c75")
    payload = next((bytes(log)[4:] for log in reversed(logs)
                    if bytes(log).startswith(magic)), None)
    if payload is None and outputs:
        raise ValueError(f"EVM entry {sig} returned no structured payload")
    decoded = evm_abi_decode([_ctype(spec) for spec in outputs], payload) if outputs else ()
    return decoded[0] if len(decoded) == 1 else tuple(decoded) if decoded else None


def _ret(r, meta, sig, fold):
    outs = meta["fns"].get(sig, {}).get("outputs", [])
    if not outs:
        return []
    v = r.abi_return
    vs = list(v) if len(outs) > 1 else [v]
    return [canon_value(x, o["type"], fold, o.get("components"))
            for x, o in zip(vs, outs)]


if __name__ == "__main__":
    main()
