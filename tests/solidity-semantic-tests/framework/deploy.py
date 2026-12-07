"""Deploy a compiled ARC56 contract to localnet."""
from __future__ import annotations

import hashlib
import json
import os
import re
from dataclasses import dataclass
from pathlib import Path
from typing import TYPE_CHECKING

import algokit_utils as au
from algosdk import encoding
from algosdk.transaction import (
    ApplicationCreateTxn,
    OnComplete,
    StateSchema,
    PaymentTxn,
    wait_for_confirmation,
)

from .avm_errors import error_kind_text, fee_shortfall, is_budget_error, register_checks
from .xchain import claim_note, evm_caller, sign

if TYPE_CHECKING:
    from .localnet import LocalNet


class DeployError(Exception):
    pass


@dataclass
class DeployedApp:
    """Handle returned from `deploy()`. Carries enough state for the call API."""
    app_id: int
    app_addr: str
    app_spec: au.Arc56Contract
    client: au.AppClient
    balance_baseline: int
    ctor_fund_wei: int
    child_mbr: int = 1_000_000  # microAlgos per child app deployed by ctor
    # --contract-abi evm: calls go from the harness's xchain account A(E) with the owner claim (framework/xchain.py)
    evm: bool = False

    def __post_init__(self):
        # A program with template variables is assembled again after substitution (_program_bytes): its program
        # counters are not the compiled ones.
        info = self.app_spec.source_info
        if info and info.approval and not self.app_spec.template_variables:
            register_checks(self.app_id, {pc: entry.error_message for entry in info.approval.source_info
                                          for pc in entry.pc if entry.error_message})


def box_child_programs(directory: Path) -> list[str]:
    """The contracts --child-programs-via-box parents of `directory` create from a box: the manifest's
    childPrograms, each provisioned with its `<C>.approval.bin`."""
    import json
    try:
        manifest = json.loads((directory / "artifact-manifest.json").read_text())
    except (json.JSONDecodeError, OSError):
        return []
    return list(manifest.get("childPrograms", []))


def _substitute_template_vars(teal: str, values: dict[str, int | str] | None = None) -> str:
    """Replace TMPL_* placeholders in TEAL with the deployer's values.

    Keys are literal `TMPL_<name>` strings (matching the placeholders in the
    TEAL); replace verbatim. Byte values may be bare hex (no `0x` prefix) —
    the bytecblock pseudo-op expects the prefix, so add it."""
    # Replace longest keys first: a key that is a prefix of another
    # (`TMPL_APPROVAL_C1` ⊂ `TMPL_APPROVAL_C10`) would otherwise corrupt the
    # longer placeholder — the trailing `0` of `C10` survives and lands on
    # the C1 value, producing an odd-length hex constant the assembler
    # rejects ("bytec N is not defined").
    for k, v in sorted((values or {}).items(), key=lambda kv: -len(kv[0])):
        if isinstance(v, int):
            # Integer template variables appear in `pushint` positions and must stay decimal. Treating
            # 123 as bytecode hex (`0x123`) silently points at app 291.
            teal = teal.replace(k, str(v))
            continue
        s = str(v)
        if all(c in "0123456789abcdefABCDEF" for c in s):
            s = "0x" + s
        teal = teal.replace(k, s)
    return teal


def _scan_ctor_forwarded_value(approval_teal: Path) -> int:
    """Detect `new X{value: N}(...)` constructor patterns and return total N.

    Approximate but conservative: an inner txn creating an app with a
    pre-funding pay group is treated as the constructor forwarding value
    to a child. The amount is read from the pushint preceding the pay
    txn's Amount field.
    """
    # Conservative: we don't try to reconstruct ATC-emitted payment groups
    # in TEAL. The semantic-tests harness historically used 0 for almost
    # every test — return 0 by default. Tests that need a non-zero
    # baseline can override balance_baseline manually.
    return 0


def _load_arc56(arc56_path: Path) -> au.Arc56Contract:
    return au.Arc56Contract.from_json(arc56_path.read_text())


def lifecycle_routes(arc56_path: Path, contract_name: str) -> dict:
    """EVM profile: the deferred-constructor lifecycle routes (`__postInit`,
    `__provisionChildProg`) as {name: {"signature", "selector",
    "completion"}} from the artifact manifest next to the ARC-56; empty in the
    ARC-4 profile, whose routes are ARC-56 methods."""
    import json as _json
    manifest = Path(arc56_path).parent / "artifact-manifest.json"
    if not manifest.exists():
        return {}
    try:
        return (_json.loads(manifest.read_text()).get("lifecycle") or {}).get(contract_name) or {}
    except (OSError, ValueError):
        return {}


def _evm_signature_types(signature: str) -> list[str]:
    """`__postInit(uint256,(address,bytes))` -> ["uint256", "(address,bytes)"]."""
    inner = signature[signature.index("(") + 1:signature.rindex(")")]
    types, depth, current = [], 0, ""
    for ch in inner:
        if ch == "," and depth == 0:
            types.append(current); current = ""
            continue
        depth += ch == "("
        depth -= ch == ")"
        current += ch
    if current:
        types.append(current)
    return types


def _evm_lifecycle_value(value, abi_type: str):
    """A harness Python value as eth_abi wants it for the EVM profile: an
    address is its exact 160-bit identity (20 bytes, or 32 whose high 12 bytes
    are zero, such as an application's address); an Algorand account has none
    and is refused, never cut to its low 20 bytes. Ints aimed at bytesN are
    big-endian bytes."""
    from algosdk import encoding as _enc
    if abi_type == "address":
        if isinstance(value, str) and len(value) == 58:
            value = _enc.decode_address(value)
        if isinstance(value, (bytes, bytearray)):
            value = bytes(value)
            if len(value) == 32 and any(value[:12]):
                raise ValueError("an Algorand account has no 160-bit address under --contract-abi evm; pass the "
                                 "Ethereum identity (harness.evm_sender for the harness's caller)")
            return "0x" + value[-20:].hex()
        if isinstance(value, int):
            return "0x" + (value % (1 << 160)).to_bytes(20, "big").hex()
        return value
    if abi_type.startswith("bytes") and abi_type != "bytes" and isinstance(value, int):
        n = int(abi_type[5:])
        return (value % (1 << (8 * n))).to_bytes(n, "big")
    if abi_type in ("bytes", "string") and isinstance(value, str) and abi_type == "bytes":
        return value.encode()
    if abi_type.endswith("]") and isinstance(value, (list, tuple)):
        element = abi_type[:abi_type.rindex("[")]
        return [_evm_lifecycle_value(v, element) for v in value]
    if abi_type.startswith("(") and isinstance(value, (list, tuple)):
        return tuple(_evm_lifecycle_value(v, t) for v, t in zip(value, _evm_signature_types(abi_type), strict=True))
    return value


def evm_lifecycle_app_args(route: dict, values: list) -> list[bytes]:
    """[selector, body] for a lifecycle route call in the EVM profile."""
    from eth_abi import encode as _evm_abi_encode
    selector = bytes.fromhex(route["selector"][2:])
    types = _evm_signature_types(route["signature"])
    if len(values) > len(types):
        raise DeployError(f"{route['signature']}: expected at most {len(types)} arguments, got {len(values)}")
    values = list(values) + [_zero_for_evm_type(t) for t in types[len(values):]]
    if not types:
        return [selector]
    return [selector, _evm_abi_encode(types, [_evm_lifecycle_value(v, t) for v, t in zip(values, types, strict=True)])]


def _zero_for_evm_type(abi_type: str):
    if abi_type == "address":
        return "0x" + "00" * 20
    if abi_type == "bool":
        return False
    if abi_type in ("bytes", "string"):
        return b"" if abi_type == "bytes" else ""
    if abi_type.startswith("bytes"):
        return bytes(int(abi_type[5:]))
    if abi_type.endswith("]"):
        element, _, count = abi_type[:-1].rpartition("[")
        return [_zero_for_evm_type(element)] * int(count) if count else []
    if abi_type.startswith("("):
        return tuple(_zero_for_evm_type(t) for t in _evm_signature_types(abi_type))
    return 0


def _manifest_hashes(directory: Path) -> dict[str, str]:
    """sha256 per file of the compile's artifact manifest ({} without one)."""
    try:
        records = json.loads((directory / "artifact-manifest.json").read_text()).get("files") or []
    except (OSError, ValueError, AttributeError):
        return {}
    return {r["path"]: r["sha256"] for r in records
            if isinstance(r, dict) and isinstance(r.get("path"), str) and isinstance(r.get("sha256"), str)}


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _program_bytes(localnet: "LocalNet", teal_path: Path, source: str, substituted: str,
                   hashes: dict[str, str]) -> bytes:
    """One program's bytecode. Unsubstituted TEAL uses the compiler's own
    .bin when the manifest vouches for both files (a test that rewrote the
    TEAL falls through); anything substituted, or still templated, is
    assembled by algod (LocalNet.assemble caches it by the exact text)."""
    if substituted == source and "TMPL_" not in source:
        binary = teal_path.with_name(teal_path.name[:-len(".teal")] + ".bin")
        expected = hashes.get(binary.name)
        if expected and hashes.get(teal_path.name) == _sha256(source.encode()) and binary.is_file():
            data = binary.read_bytes()
            if _sha256(data) == expected:
                if os.environ.get("PUYASOL_VERIFY_PROGRAM_BIN") and data != localnet.assemble(source):
                    raise DeployError(f"{binary.name} differs from algod's assembly of {teal_path.name}")
                return data
    return localnet.assemble(substituted)


def compile_programs(
    localnet: "LocalNet",
    artifacts: dict,
    template_values: dict[str, int | str] | None = None,
) -> tuple[bytes, bytes]:
    """The approval and clear bytecode after applying deploy-time templates."""
    programs, hashes = [], _manifest_hashes(artifacts["approval_teal"].parent)
    for key in ("approval_teal", "clear_teal"):
        teal_path = artifacts[key]
        source = teal_path.read_text()
        substituted = _substitute_template_vars(source, template_values)
        programs.append(_program_bytes(localnet, teal_path, source, substituted,
                                       hashes if teal_path.parent == artifacts["approval_teal"].parent
                                       else _manifest_hashes(teal_path.parent)))
    return programs[0], programs[1]


_DELEGATE_CREATE_NOTE = "pdlg:new"


def is_creation_program(app_spec, lifecycle: dict) -> bool:
    """Whether `<C>` is the creation program of a contract built as a creation and a runtime program
    (--creation-runtime-separation), as the compiler's outputs state it: its deferred-constructor routes must be
    UpdateApplication calls. The ARC-56 says so under the ARC-4 profile, the manifest's lifecycle routes under the
    EVM profile (they are empty under ARC-4, and the ARC-56 has no methods under the EVM profile)."""
    if any(route.get("completion") == "UpdateApplication" for route in lifecycle.values()):
        return True
    routes = [m for m in app_spec.methods if m.name == "__postInit"]
    return bool(routes) and all(list(m.actions.call) == ["UpdateApplication"] for m in routes)


def _fresh_creator(localnet: "LocalNet"):
    """A funded throwaway creator with the LocalNet surface deploy() uses."""
    from types import SimpleNamespace
    from algosdk import account as _account
    from algosdk.atomic_transaction_composer import AccountTransactionSigner
    key, address = _account.generate_account()
    fund = PaymentTxn(localnet.account.address, localnet.suggested_params(), address, 50_000_000,
                      note=os.urandom(8))
    wait_for_confirmation(localnet.algod,
                          localnet.algod.send_transaction(fund.sign(localnet.account.private_key)), 4)
    localnet.client.account.set_signer(address, AccountTransactionSigner(key))

    class _AsCreator:
        account = SimpleNamespace(address=address, private_key=key)

        def __getattr__(self, name):
            return getattr(localnet, name)

    return _AsCreator()


def deploy(
    localnet: "LocalNet",
    artifacts: dict,
    *,
    ctor_args: list | None = None,
    fund_wei: int = 0,
    extra_funding_microalgos: int = 0,
    postinit_args: list | None = None,
    postinit_budget_pool: int = 0,
    postinit_inner_txns: int = 0,
    skip_postinit: bool = False,
    defer_postinit: bool = False,
    reserve_program_pages: int = 0,
    template_values: dict[str, int | str] | None = None,
    exact_schema: bool = True,
    delegate_programs: dict[str | bytes, bytes] | None = None,
    creation_runtime_separation: bool | None = None,
) -> DeployedApp:
    """Deploy the given compiled-contract artifacts. Raises DeployError on failure.

    artifacts: dict with keys 'arc56', 'approval_teal', 'clear_teal' (Path each).
    ctor_args: list of Python values matched against the constructor's
        ARC4 param types (one Python value per param). Passed as
        ApplicationArgs[0..N-1] to the create txn.
    fund_wei: extra microAlgos added on top of the default min-balance funding.
        Maps to Solidity `constructor() payable; new X{value: ...}` semantics.
    postinit_args: list of Python values for __postInit if your constructor
        body needs to run after the create txn (boxes, etc.). When None,
        __postInit is called with no args if present.
    skip_postinit: install the program without running a deferred
        constructor: a bootstrap program approves one update that installs
        it (not for --delegatable). This is the proxy-runtime replay
        model: implementation constructors bake runtime/immutable values but
        their storage writes occur in the implementation account, never in
        proxy storage.
    defer_postinit: leave a deferred constructor pending. Until the caller
        runs __postInit, every other route rejects.
    exact_schema: use precisely the ARC-56 state schema (default), so an
        under-declared schema fails; False pads globals to 16/16.
    creation_runtime_separation: the artifacts were compiled with
        --creation-runtime-separation and the contract defers its
        constructor: `<C>` is its creation program and `<C>__runtime` what
        the application runs afterwards. The application is created with
        the first, and __postInit is sent as the
        UpdateApplication call that installs the second. The returned
        handle carries the runtime program's ARC-56. None (the default):
        as the outputs state it (`is_creation_program`), so a suite run
        with the option in PUYA_SOL_EXTRA_ARGS deploys every pair as one.
    """
    app_spec = _load_arc56(artifacts["arc56"])
    lifecycle = lifecycle_routes(artifacts["arc56"], app_spec.name)
    algod = localnet.algod
    # --delegatable: a fresh creator deploys and publishes the program into
    # "__cp_$delegate", then is rekeyed to the app for good (delegate copies
    # are created in its name) before the designated deployer runs the
    # constructor.
    # A delegatable build has a runtime-only program next to the approval
    # (its copies run it); a full program published for --child-programs-via-
    # box copies still parses the copy-creation note itself.
    runtime_teal = artifacts["approval_teal"].with_name(
        artifacts["approval_teal"].name.replace(".approval.teal", "__runtime.approval.teal"))
    if creation_runtime_separation is None:
        creation_runtime_separation = is_creation_program(app_spec, lifecycle)
    if creation_runtime_separation and not runtime_teal.exists():
        raise DeployError("creation_runtime_separation: no runtime program beside "
                          + artifacts["approval_teal"].name)
    delegatable = not creation_runtime_separation and (
        runtime_teal.exists() or _DELEGATE_CREATE_NOTE in artifacts["approval_teal"].read_text())
    deployer = _fresh_creator(localnet) if delegatable else localnet
    # The EVM profile has no msg.sender for an Algorand account: an Ethereum key's xchain account creates the
    # application (the constructor runs as its creator) and sends the constructor with the owner claim.
    evm = bool(artifacts.get("evm"))
    caller = evm_caller(localnet) if evm else localnet
    if evm and not delegatable:
        deployer = caller
    schema = app_spec.state.schema
    global_ints, global_bytes = schema.global_state.ints, schema.global_state.bytes
    if creation_runtime_separation:
        # The schema is fixed at creation: it holds what either program declares.
        runtime_schema = _load_arc56(artifacts["arc56"].with_name(
            artifacts["arc56"].name.replace(".arc56.json", "__runtime.arc56.json"))).state.schema
        global_ints = max(global_ints, runtime_schema.global_state.ints)
        global_bytes = max(global_bytes, runtime_schema.global_state.bytes)
    global_schema = StateSchema(
        num_uints=global_ints if exact_schema else 16,
        num_byte_slices=global_bytes if exact_schema else 16,
    )
    local_schema = StateSchema(
        num_uints=schema.local_state.ints if exact_schema else 0,
        num_byte_slices=schema.local_state.bytes if exact_schema else 0,
    )

    approval_bin, clear_bin = compile_programs(
        localnet, artifacts, template_values)
    # Delegate copies run the runtime-only program (no constructor).
    published_bin = approval_bin
    if delegatable and runtime_teal.exists():
        published_bin, _ = compile_programs(
            localnet, {**artifacts, "approval_teal": runtime_teal}, template_values)

    # algod caps the SUM of approval + clear at (1 + extra_pages) * 2048,
    # not the max of the two individually. snark.sol hits this: approval=6142
    # + clear=4 = 6146, which needs extra_pages=3 (budget 8192), not 2 (6144).
    page_size = 2048
    total_program_bytes = len(approval_bin) + len(clear_bin)
    # The application is created with the pages of the larger program (an update could change them since
    # consensus v42's AppSizeUpdates; creating with them is simpler).
    install = None
    if creation_runtime_separation:
        install = compile_programs(localnet, {**artifacts, "approval_teal": runtime_teal}, template_values)
        total_program_bytes = max(total_program_bytes, len(install[0]) + len(install[1]))
    extra_pages = max(
        int(reserve_program_pages),
        max(0, (total_program_bytes - 1) // page_size),
    )

    # Consensus v42 raises the absolute limit from 3 to 7 extra pages: 16 KiB
    # total. Bytes above the old four-page allowance are charged a small fee
    # and count against the create transaction's box-I/O write budget. The fee
    # below already has ample headroom; empty box refs contribute 2048 bytes of
    # I/O budget apiece and do not grant access to any actual box.
    max_extra_pages = 7
    free_program_bytes = 4 * page_size
    charged_program_bytes = max(0, total_program_bytes - free_program_bytes)
    write_budget_refs = (charged_program_bytes + page_size - 1) // page_size
    if extra_pages > max_extra_pages:
        raise DeployError(
            f"program exceeds AVM 16KB cap: approval={len(approval_bin)}B + "
            f"clear={len(clear_bin)}B needs extra_pages={extra_pages} "
            f"(max {max_extra_pages}); "
            "not a compiler bug — use helper extraction or state-preserving "
            "code paging")

    # A constructor with parameters always defers to __postInit, which takes
    # them (the create call reads none); others encode into ApplicationArgs.
    app_args = None
    deferred = any(m.name == "__postInit" for m in app_spec.methods) or "__postInit" in lifecycle
    if ctor_args and not deferred:
        app_args = _encode_ctor_args(ctor_args, app_spec, artifacts)

    sp = localnet.suggested_params()
    sp.flat_fee = True
    sp.fee = max(sp.min_fee, 1000) * 8

    # skip_postinit: the compiled program is installed without its creation call and its constructor (an
    # implementation behind a proxy, whose constructor ran in its own account). A bootstrap program, created with
    # the contract's schema and pages, approves one update by its creator, which installs the compiled program;
    # its pending-constructor flag is then never set, as once the constructor has finished.
    without_constructor = bool(skip_postinit) and deferred
    if skip_postinit and defer_postinit:
        raise ValueError("skip_postinit and defer_postinit are exclusive")
    if without_constructor and delegatable:
        raise DeployError("skip_postinit: a delegatable program designates its deployer at creation, so it "
                          "cannot be installed without its creation call")
    created = (localnet.assemble(_BOOTSTRAP_APPROVAL), localnet.assemble(_BOOTSTRAP_CLEAR)) \
        if without_constructor else (approval_bin, clear_bin)

    create_txn = ApplicationCreateTxn(
        sender=deployer.account.address,
        sp=sp,
        on_complete=OnComplete.NoOpOC,
        approval_program=created[0],
        clear_program=created[1],
        global_schema=global_schema,
        local_schema=local_schema,
        extra_pages=extra_pages,
        boxes=[(0, b"")] * write_budget_refs,
        app_args=None if without_constructor else app_args,
        # --delegatable: the harness account is the designated deployer (the
        # constructor's msg.sender); the fresh creator is rekeyed away.
        accounts=[caller.account.address] if delegatable else None,
        # Unique note: two xdist workers deploying the SAME fixture bytecode
        # in the same round would otherwise build IDENTICAL create txns —
        # same txid, second submit rejected "already in ledger". From an
        # xchain account it starts with the owner claim, as every call the
        # deployer sends does.
        note=claim_note(deployer.account),
    )
    signed = sign(deployer.account, create_txn)
    try:
        txid = algod.send_transaction(signed)
        result = wait_for_confirmation(algod, txid, 4)
    except Exception as e:
        _m = str(e)
        raise DeployError("create txn failed: "
                          + (_m[:120] + " … " + _m[-260:] if len(_m) > 400 else _m)) from e
    app_id = result["application-index"]
    if without_constructor:
        _install_program(algod, deployer, sp, app_id, install or (approval_bin, clear_bin))

    app_addr = encoding.encode_address(
        encoding.checksum(b"appID" + app_id.to_bytes(8, "big"))
    )

    # Fund: base MBR + state schema + headroom for inner txns + ctor value forward
    min_balance = (100_000 + 28_500 * global_schema.num_uints
                   + 50_000 * global_schema.num_byte_slices + 10_000_000)
    total_fund = min_balance + fund_wei + extra_funding_microalgos
    sp2 = localnet.suggested_params()
    pay = PaymentTxn(
        localnet.account.address, sp2, app_addr, total_fund, note=os.urandom(8)
    )
    wait_for_confirmation(
        algod, algod.send_transaction(pay.sign(localnet.account.private_key)), 4
    )

    # --child-programs-via-box: stream child approval programs into their
    # "__cp_<Child>" boxes before __postInit runs the `new C()` creates.
    _provision_child_program_boxes(
        algod, deployer, app_id, app_spec, app_addr, artifacts,
        {"$delegate": published_bin, **(delegate_programs or {})} if delegatable else None,
        lifecycle=lifecycle)

    # The creator goes to the app for good before the constructor, which can
    # then create delegate copies in its name. A harness-run __postInit takes
    # the rekey into its own group; otherwise it is sent alone here.
    postinit_spec = next(
        (m for m in app_spec.methods if m.name == "__postInit"), None
    )
    postinit_route = lifecycle.get("__postInit")  # EVM profile
    has_postinit = postinit_spec is not None or postinit_route is not None
    rekey_in_postinit = delegatable and has_postinit and not defer_postinit
    if delegatable and not rekey_in_postinit:
        rekey = PaymentTxn(deployer.account.address, localnet.suggested_params(), deployer.account.address, 0,
                           rekey_to=app_addr, note=os.urandom(8))
        wait_for_confirmation(algod, algod.send_transaction(rekey.sign(deployer.account.private_key)), 4)

    app_client = au.AppClient(
        au.AppClientParams(
            algorand=localnet.client,
            app_spec=app_spec,
            app_id=app_id,
            default_sender=localnet.account.address,
        )
    )

    # Call __postInit if present (writes ctor-allocated state to boxes etc.)
    if has_postinit and not defer_postinit and not without_constructor:
        # Opcode budget is a RESOURCE, not a semantic property: a ctor that
        # initialises aggregates costs far more than a scalar one,
        # and the right pool size is not knowable per test. Escalate on the
        # budget error only (any other failure propagates unchanged).
        _pool = postinit_budget_pool
        _fee_bump = 0
        while True:
            try:
                _call_postinit(
                    algod=algod,
                    localnet=caller,
                    app_id=app_id,
                    app_spec=app_spec,
                    postinit_spec=postinit_spec,
                    ctor_args=ctor_args,
                    postinit_args=postinit_args,
                    budget_pool=_pool,
                    inner_txns=postinit_inner_txns,
                    fee_bump=_fee_bump,
                    rekey_creator=deployer.account if rekey_in_postinit else None,
                    route=postinit_route,
                    install=install,
                )
                break
            except Exception as e:
                # the group holds the call + inner txns + helpers, and AVM
                # caps a group at 16 — never escalate past what fits
                _cap = 14 - int(postinit_inner_txns or 0) - int(rekey_in_postinit)
                msg = str(e)
                # inner-txn fee shortfall ("group fee X too small (needs Y
                # more)"): the ctor spawned more inner txns than
                # postinit_inner_txns declared (each `new C()` adds a
                # __postInit). Pool helpers are FEE-NEUTRAL (each adds 1000
                # and consumes 1000), so the shortfall goes straight onto the
                # call's flat fee.
                fee_short = "fee" in msg and "too small" in msg
                if fee_short and _fee_bump < 32_000:
                    need = fee_shortfall(msg)
                    _fee_bump += (3_000 if need is None else need) + 1_000
                    continue
                if "budget exceeded" not in msg or _pool >= _cap:
                    raise
                _pool = min(max(4, _pool * 2), _cap)

    # Read balance after postInit so child-app deployments and box MBR are
    # already subtracted from the baseline.
    # A contract's own balance is what it can spend (address(this).balance excludes the minimum balance).
    try:
        info = algod.account_info(app_addr)
        post_bal = info["amount"] - info.get("min-balance", 0)
    except Exception:
        post_bal = 0
    forwarded = _scan_ctor_forwarded_value(artifacts["approval_teal"])
    baseline = post_bal - fund_wei + forwarded

    if creation_runtime_separation and not defer_postinit:
        # The application now runs the runtime program: calls go by its interface.
        app_spec = _load_arc56(artifacts["arc56"].with_name(
            artifacts["arc56"].name.replace(".arc56.json", "__runtime.arc56.json")))
        app_client = au.AppClient(au.AppClientParams(
            algorand=localnet.client, app_spec=app_spec, app_id=app_id, default_sender=localnet.account.address))

    return DeployedApp(
        app_id=app_id,
        app_addr=app_addr,
        app_spec=app_spec,
        client=app_client,
        balance_baseline=baseline,
        ctor_fund_wei=fund_wei,
        evm=evm,
    )


def _encode_ctor_args(values: list, app_spec, artifacts) -> list[bytes]:
    """Encode ctor args.

    The new framework expects callers to pass Python values that match the
    constructor's ARC4 param types directly. If the test wants the legacy
    EVM-style flat grouping (each param is a tuple/struct), the test should
    pass already-grouped values.
    """
    from algosdk import abi as _abi

    # Try to discover param types from __postInit (canonical) or constructor
    method = next((m for m in app_spec.methods if m.name == "__postInit"), None)
    if not method:
        method = next((m for m in app_spec.methods if m.name == "constructor"), None)
    if not method:
        # No spec — fall back to per-value default encoding
        return [_default_encode(v) for v in values]
    if len(values) != len(method.args):
        raise DeployError(
            f"constructor argument count mismatch: expected {len(method.args)}, "
            f"got {len(values)}"
        )

    encoded: list[bytes] = []
    for spec, val in zip(method.args, values):
        try:
            t = _abi.ABIType.from_string(str(spec.type))
            encoded.append(t.encode(val))
        except Exception:
            encoded.append(_default_encode(val))
    return encoded


def _default_encode(v) -> bytes:
    if isinstance(v, bytes):
        return v
    if isinstance(v, str):
        # Algorand address (58-char base32)? Decode to the 32-byte payload.
        # Otherwise treat as raw string (ASCII bytes).
        if len(v) == 58:
            try:
                from algosdk import encoding as _enc
                return _enc.decode_address(v)
            except Exception:
                pass
        return v.encode()
    if isinstance(v, bool):
        # Constructor reads bool via `extract_uint64` (8-byte field) so encode
        # as itob(1)/itob(0) rather than ARC4 1-byte `\x80`/`\x00`.
        return (1 if v else 0).to_bytes(8, "big")
    if isinstance(v, int):
        # 32-byte big-endian (Solidity uint256 default)
        return v.to_bytes(32, "big", signed=v < 0)
    if isinstance(v, (list, tuple)):
        # Static array fallback: concat each element's default-encoding.
        return b"".join(_default_encode(x) for x in v)
    raise TypeError(f"can't default-encode {type(v).__name__}")


_MIN_BALANCE_RE = re.compile(r"account ([A-Z2-7]{58}).{0,120}?balance (\d+) below min (\d+)")
_OVERSPEND_RE = re.compile(r"overspend \(account ([A-Z2-7]{58})")


def topup_min_balance(algod, localnet, error: Exception) -> bool:
    """Fund an account whose min balance outgrew its funds, if that is the failure.

    Box MBR is 2500 + 400*(name+size) per box and every `new C()` grants
    the child 4 ALGO and raises the creator's own min balance (created-app params
    MBR). Tests don't model balances and EVM has no MBR analogue, so read the
    shortfall off algod's message (`balance B below min M`, or an overspend) and
    pay it plus slack instead of re-tuning flat funding. Returns True if a payment
    was sent (the caller retries once).
    """
    message = str(error)
    if match := _MIN_BALANCE_RE.search(message):
        address, amount = match.group(1), int(match.group(3)) - int(match.group(2)) + 8_000_000
    elif match := _OVERSPEND_RE.search(message):
        address, amount = match.group(1), 12_000_000
    else:
        return False
    try:
        sp = localnet.suggested_params()
        pay = PaymentTxn(localnet.account.address, sp, address, amount, note=os.urandom(8))
        wait_for_confirmation(algod, algod.send_transaction(sign(localnet.account, pay)), 4)
        return True
    except Exception:
        return False


def _install_fields(install: tuple[bytes, bytes] | None) -> dict:
    """The fields that make a lifecycle call the UpdateApplication that installs the runtime program
    (--creation-runtime-separation): the completion, the two programs, and the empty box references that pay for
    the bytes above four pages, as at creation."""
    from algosdk.transaction import OnComplete
    if install is None:
        return {"on_complete": OnComplete.NoOpOC}
    charged = max(0, len(install[0]) + len(install[1]) - 4 * 2048)
    fields = {"on_complete": OnComplete.UpdateApplicationOC, "approval_program": install[0],
              "clear_program": install[1]}
    if charged:
        fields["boxes"] = [(0, b"")] * ((charged + 2047) // 2048)
    return fields


_BOOTSTRAP_APPROVAL = """#pragma version 10
txn ApplicationID
bz created
txn OnCompletion
pushint 4 // UpdateApplication
==
txn Sender
global CreatorAddress
==
&&
return
created:
pushint 1
return
"""
_BOOTSTRAP_CLEAR = "#pragma version 10\npushint 1\n"


def _install_program(algod, creator, sp, app_id: int, programs: tuple[bytes, bytes]) -> None:
    """The creator's update that replaces the bootstrap program with `programs` (skip_postinit)."""
    from algosdk.transaction import ApplicationUpdateTxn
    fields = _install_fields(programs)
    fields.pop("on_complete")
    update = ApplicationUpdateTxn(creator.account.address, sp, app_id, note=os.urandom(8), **fields)
    try:
        wait_for_confirmation(algod, algod.send_transaction(sign(creator.account, update)), 4)
    except Exception as e:
        raise DeployError(f"installing the program without its constructor failed: {str(e)[:300]}") from e


def _call_postinit(
    *,
    algod,
    localnet,
    app_id: int,
    app_spec,
    postinit_spec,
    ctor_args: list | None,
    postinit_args: list | None,
    budget_pool: int = 0,
    fee_bump: int = 0,
    inner_txns: int = 0,
    topped_up: bool = False,
    amplify: bool = False,
    rekey_creator=None,
    route: dict | None = None,
    install: tuple[bytes, bytes] | None = None,
) -> None:
    """Call the __postInit method, populating box refs via simulate.
    install: the runtime program the call installs (--creation-runtime-separation): the call is then an
        UpdateApplication.
    route: the EVM profile's lifecycle route (keccak selector + EVM body);
        None in the ARC-4 profile, where `postinit_spec` is the ARC-56 method.

    budget_pool: when > 0, prepend that many no-op app calls to the shared
        budget helper. Each helper call adds 700 to the group's pooled
        opcode budget (every app call does, whatever its fee).
    inner_txns: number of inner txns the constructor body issues. Each
        contributes 1000 microalgos to the postinit's flat fee so the
        outer group covers their fees.
    amplify: each helper call also issues call._OPUP_DEPTH OpUp inner calls
        (the call path's amplified pool) for initializers past ~11k opcodes.
    rekey_creator: a delegatable app's fresh creator account; its rekey to the
        app leads the group, its fee pooled here.
    """
    import os
    from algosdk.atomic_transaction_composer import (
        AtomicTransactionComposer,
        TransactionWithSigner,
    )
    from algosdk.transaction import ApplicationCallTxn, OnComplete

    sender = localnet.account.address
    signer = localnet.client.account.get_signer(sender)
    sp = localnet.suggested_params()
    sp.flat_fee = True
    base_extra = max(4, inner_txns + 1)
    sp.fee = (1000 * (budget_pool + base_extra) if (budget_pool or inner_txns) else 4000) + fee_bump
    from .call import _OPUP_DEPTH
    opup_depth = _OPUP_DEPTH if amplify else 0
    sp.fee += 1000 * budget_pool * opup_depth
    sp.fee += 1000 * bool(rekey_creator)

    # Padding and ABI coercion below mutate the list. Work on a copy so a
    # caller can safely reuse its ctor_args/postinit_args after deployment.
    args = list(postinit_args if postinit_args is not None else (ctor_args or []))
    abi_method = postinit_spec.to_abi_method() if route is None else None
    if abi_method is not None and len(args) > len(abi_method.args):
        raise DeployError(
            f"__postInit argument count mismatch: expected at most "
            f"{len(abi_method.args)}, got {len(args)}"
        )
    # Pad missing trailing args with zero values
    while abi_method is not None and len(args) < len(abi_method.args):
        args.append(_zero_for_type(str(abi_method.args[len(args)].type)))
    # Coerce bare ints aimed at byte[N] params (fn-ptr carriers: the EVM
    # fixture spells a fn ptr as one packed word) to N big-endian bytes, and
    # ints aimed at address params to the canonical 32-byte form (algosdk's
    # address codec takes base32/bytes32, not ints).
    for i, spec in enumerate(abi_method.args[: len(args)] if abi_method is not None else []):
        t = str(spec.type)
        if not (isinstance(args[i], int) and not isinstance(args[i], bool)):
            continue
        if t.startswith("byte[") and t != "byte[]":
            n = int(t[5:-1])
            args[i] = list((args[i] % (1 << (8 * n))).to_bytes(n, "big"))
        elif t == "address":
            args[i] = (args[i] % (1 << 256)).to_bytes(32, "big")

    atc = AtomicTransactionComposer()
    if rekey_creator is not None:
        from algosdk import logic
        from algosdk.atomic_transaction_composer import AccountTransactionSigner
        sp_rekey = localnet.suggested_params()
        sp_rekey.flat_fee = True
        sp_rekey.fee = 0
        rekey = PaymentTxn(rekey_creator.address, sp_rekey, rekey_creator.address, 0,
                           rekey_to=logic.get_application_address(app_id), note=os.urandom(8))
        atc.add_transaction(TransactionWithSigner(rekey, AccountTransactionSigner(rekey_creator.private_key)))
    if budget_pool > 0:
        helper_id = localnet.budget_helper_id
        sp_dummy = localnet.suggested_params()
        sp_dummy.flat_fee = True
        sp_dummy.fee = 0
        for i in range(budget_pool):
            dummy = ApplicationCallTxn(
                sender=sender,
                sp=sp_dummy,
                index=helper_id,
                on_complete=OnComplete.NoOpOC,
                note=os.urandom(8),
                app_args=[opup_depth.to_bytes(8, "big")] if amplify else None,
                foreign_apps=[localnet.budget_target_id] if amplify and i == 0 else None,  # shared by the group
            )
            atc.add_transaction(TransactionWithSigner(dummy, signer))
    if route is not None:
        atc.add_transaction(TransactionWithSigner(ApplicationCallTxn(
            sender=sender, sp=sp, index=app_id,
            app_args=evm_lifecycle_app_args(route, args), note=claim_note(localnet.account),
            **_install_fields(install)), signer))
    else:
        atc.add_method_call(
            app_id=app_id,
            method=abi_method,
            sender=sender,
            sp=sp,
            signer=signer,
            method_args=args[: len(abi_method.args)],
            note=os.urandom(8),
            **_install_fields(install),
        )
    retry = dict(algod=algod, localnet=localnet, app_id=app_id, app_spec=app_spec,
                 postinit_spec=postinit_spec, ctor_args=ctor_args, postinit_args=postinit_args,
                 inner_txns=inner_txns, rekey_creator=rekey_creator, route=route, install=install)
    try:
        atc = au.populate_app_call_resources(atc, algod)
        atc.execute(algod, wait_rounds=4)
    except Exception as e:
        # Box MBR outgrew the flat deploy funding — top up by the reported
        # shortfall and retry once.
        if not topped_up and topup_min_balance(algod, localnet, e):
            return _call_postinit(**retry, budget_pool=budget_pool, fee_bump=fee_bump,
                                  topped_up=True, amplify=amplify)
        # Reference-array overflow (>8 foreign refs on the single postinit txn):
        # retry with dummy helper txns — each group txn carries 8 more refs.
        msg = error_kind_text(e)
        if budget_pool == 0 and ("box reference" in msg or "unavailable" in msg
                                 or is_budget_error(e)):
            return _call_postinit(**retry, budget_pool=8, fee_bump=fee_bump, topped_up=topped_up)
        # Still over the plain pool's ~11k opcodes: amplify like the call path.
        if not amplify and "budget" in msg:
            return _call_postinit(**retry, budget_pool=15 - bool(rekey_creator), fee_bump=fee_bump,
                                  topped_up=topped_up, amplify=True)
        raise DeployError(f"__postInit failed: {str(e)[:300]}") from e


def child_box_name(child: str | bytes) -> bytes:
    """The box --child-programs-via-box provisions a child's program in: b"__cp_" ++ its name, cut to the 64 bytes
    of a box name, and one byte shorter when it would be 32 bytes long (a storage-slot key length)."""
    name = b"__cp_" + (child if isinstance(child, bytes) else child.encode())
    name = name[:64]
    return name[:31] if len(name) == 32 else name


def _provision_child_program_boxes(
    algod, localnet, app_id: int, app_spec, app_addr: str, artifacts: dict,
    extra_programs: dict[str, bytes] | None = None, lifecycle: dict | None = None,
) -> None:
    """--child-programs-via-box: stream each child approval program into its
    "__cp_<Child>" box via the synthesized __provisionChildProg method.

    The method's presence in the arc56 IS the flag signal (it is only
    synthesized for contracts whose `new C()` loads box pages); the children
    are the manifest's childPrograms and their compiled .bin feeds the box."""
    import json as _json
    import os
    from algosdk.atomic_transaction_composer import AtomicTransactionComposer
    from algosdk.transaction import PaymentTxn

    prov_spec = next(
        (m for m in app_spec.methods if m.name == "__provisionChildProg"), None)
    prov_route = (lifecycle or {}).get("__provisionChildProg")  # EVM profile
    if prov_spec is None and prov_route is None:
        return
    directory = artifacts["approval_teal"].parent
    programs: dict[str, bytes] = dict(extra_programs or {})
    # Only children this program creates from a box (its `new C()` sites name
    # "__cp_<Child>"); a delegatable program has the method for its own
    # delegate box alone.
    approval_text = artifacts["approval_teal"].read_text()
    for child in box_child_programs(directory):
        if child_box_name(child).decode() not in approval_text:
            continue
        programs[child] = (directory / f"{child}.approval.bin").read_bytes()

    sender = localnet.account.address
    signer = localnet.client.account.get_signer(sender)
    method = prov_spec.to_abi_method() if prov_spec is not None else None
    # --delegate-routes: more published programs ("$delegate..." keys) and
    # route boxes (b"r" ++ selector keys, the program box name as content).
    for child, program in sorted(programs.items(), key=lambda item: str(item[0])):
        box_name = child_box_name(child)
        # Box MBR lands on the app account at box_create time — fund it first.
        mbr = 2500 + 400 * (len(box_name) + len(program)) + 1000
        sp_pay = localnet.suggested_params()
        pay = PaymentTxn(sender, sp_pay, app_addr, mbr, note=os.urandom(8))
        wait_for_confirmation(
            algod,
            algod.send_transaction(sign(localnet.account, pay)), 4)
        # ≤1900-byte chunks keep each call's app-args under 2048 bytes, the total without a surcharge.
        chunk = 1900
        # Writing a box spends I/O quota for its whole size (2 KiB per box
        # reference, at most 8 per txn): large programs (e.g. a published
        # --delegatable implementation) need empty references from helper
        # calls pooled in the same group.
        refs = -(-(len(program) + 1) // 2048) + 1      # box quota (+1 margin)
        pool = 0 if refs <= 6 else -(-(refs - 6) // 8)  # the call keeps ~6
        for off in range(0, len(program), chunk):
            atc = AtomicTransactionComposer()
            sp = localnet.suggested_params()
            sp.flat_fee = True
            sp.fee = 2000 + 1000 * pool
            if pool:
                from algosdk.atomic_transaction_composer import TransactionWithSigner
                from algosdk.transaction import ApplicationCallTxn, OnComplete
                sp_pool = localnet.suggested_params()
                sp_pool.flat_fee = True
                sp_pool.fee = 0
                for _ in range(pool):
                    atc.add_transaction(TransactionWithSigner(ApplicationCallTxn(
                        sender=sender, sp=sp_pool, index=localnet.budget_helper_id,
                        on_complete=OnComplete.NoOpOC, note=os.urandom(8),
                        boxes=[(0, b"")] * 8), signer))
            if method is None:
                from algosdk.atomic_transaction_composer import TransactionWithSigner
                from algosdk.transaction import ApplicationCallTxn, OnComplete
                atc.add_transaction(TransactionWithSigner(ApplicationCallTxn(
                    sender=sender, sp=sp, index=app_id, on_complete=OnComplete.NoOpOC,
                    app_args=evm_lifecycle_app_args(
                        prov_route, [box_name, len(program), off, program[off:off + chunk]]),
                    note=claim_note(localnet.account)), signer))
            else:
                atc.add_method_call(
                    app_id=app_id, method=method, sender=sender, sp=sp,
                    signer=signer,
                    method_args=[box_name, len(program), off,
                                 program[off:off + chunk]],
                    note=os.urandom(8))
            try:
                atc = au.populate_app_call_resources(atc, algod)
                atc.execute(algod, wait_rounds=4)
            except Exception as e:
                raise DeployError(
                    f"__provisionChildProg({child}, off={off}) failed: "
                    f"{str(e)[:300]}") from e


def _zero_for_type(t: str):
    if t == "bool":
        return False
    if t == "string":
        return ""
    if t.endswith("[]"):
        return []
    if t.startswith("byte["):
        try:
            n = int(t[5:-1])
        except ValueError:
            n = 0
        return [0] * n
    if t.startswith(("uint", "int")):
        return 0
    return 0
