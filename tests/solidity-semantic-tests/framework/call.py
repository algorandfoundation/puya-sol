"""Call a deployed contract method.

The framework exposes a typed Result:
  - result.abi_return   — the decoded return value, exactly as algosdk
                          presents it given the arc56 return type.
  - result.logs         — list of bytes from log opcodes (Solidity events).
  - result.reverted     — True if the call failed.
  - result.revert_data  — raw revert bytes (when available; populated via simulate).

Calls go through algokit's AppClient + ATC; failures are re-simulated to
capture revert reasons. A call that reverts raises UnexpectedRevert unless it
passed expect_revert (simulate only) or allow_revert=True. An expected revert is
a failure of the program; a call that fails on a platform limit instead raises
WrongFailure unless expect_revert names that limit. simulate=True
simulates and returns either outcome (a view read in a replay or an oracle).
"""
from __future__ import annotations

import os
from copy import deepcopy
from dataclasses import dataclass, field
from typing import Any

import algokit_utils as au
from algosdk import encoding
from algosdk.atomic_transaction_composer import (
    AtomicTransactionComposer,
    TransactionWithSigner,
    AccountTransactionSigner,
)
from algosdk.transaction import PaymentTxn, ApplicationCallTxn, BoxReference, OnComplete
from algosdk.v2client.models import SimulateRequest

from .xchain import claim_note
from .avm_errors import (failed_check, failure_class,
                         is_budget_error as _is_budget_error,
                         fee_shortfall,
                         is_fee_error as _is_fee_error,
                         is_resource_error as _is_resource_error)
from .deploy import topup_min_balance
from .revert import EXPECTATIONS, classify_revert, expectations, failed_on, Reverted, ErrorString, Panic, RawRevert

# App ids that proved to need populate_app_call_resources (box-backed storage,
# inner app calls). First call on an app is submitted optimistically without
# the populate SIMULATE; if it fails and the populated retry succeeds, the app
# lands here so subsequent calls populate up front. Session-lifetime is fine:
# app ids are unique per localnet session.
_needs_populate: set[int] = set()

# Diagnostics: the resource-populate/simulate machinery has several layered
# retries whose failures used to be silently swallowed — record the last ones
# so a final failure can name the REAL first cause.
_LAST_POPULATE_ERROR: str = ""
_LAST_POOL_EXEC_ERROR: str = ""

# Keep the resource ceiling in one place. Chainwide replay uses the same
# calculation to fund deterministic senders before a run; otherwise a clean
# LocalNet can exhaust a sender while constructing the retry group and surface
# the main call's secondary opcode-budget error instead.
_MIN_TXN_FEE = 1_000
_MAX_GROUP_SIZE = 16
_MAX_BUDGET_POOL = _MAX_GROUP_SIZE - 1
_OPUP_DEPTH = 16
# Budget-pool tiers: plain, half-depth amplification, full amplification.
_AMPLIFY_TIERS = (False, _OPUP_DEPTH // 2, True)
_INNER_TXN_FEE_HEADROOM = 16_000


def raw_call_fee_ceiling(*, extra_fee: int = 0,
                         payment_wei: int = 0,
                         pool_size: int = _MAX_BUDGET_POOL) -> int:
    """Maximum committed group fee for one raw call and its OpUp retry.

    Failed optimistic attempts commit no fee. A successful amplified retry
    commits the main transaction's pooled fee and, for a payable call, the
    adjacent payment transaction's fee. The transferred value is excluded;
    callers budget that independently.
    """
    pool_size = min(
        pool_size,
        _MAX_GROUP_SIZE - 1 - (1 if payment_wei > 0 else 0),
    )
    main_fee = (
        _MIN_TXN_FEE * (pool_size + 2)
        + extra_fee
        + _MIN_TXN_FEE * pool_size * _OPUP_DEPTH
        + _INNER_TXN_FEE_HEADROOM
    )
    return main_fee + (_MIN_TXN_FEE if payment_wei > 0 else 0)


def _rebalance_group_app_references(atc: AtomicTransactionComposer) -> None:
    """Keep populated app-call resources below the per-transaction cap.

    Resource population can put foreign apps and named boxes on the same
    budget-helper transaction until their combined count exceeds
    MaxAppTotalTxnReferences (8), although those resources are shared by the
    whole group. Move boxes to spare helpers while translating their app index;
    resource identity and group visibility stay unchanged.
    """
    max_refs = 8
    app_txns = [item.txn for item in atc.txn_list
                if isinstance(item.txn, ApplicationCallTxn)]

    def count(txn):
        return sum(len(getattr(txn, field, None) or []) for field in (
            "accounts", "foreign_apps", "foreign_assets", "boxes"))

    def box_app_id(txn, box):
        if box.app_index == 0:
            return txn.index
        return (txn.foreign_apps or [])[box.app_index - 1]

    for source in app_txns:
        while count(source) > max_refs and source.boxes:
            moved = False
            for box in list(reversed(source.boxes)):
                app_id = box_app_id(source, box)
                for target in app_txns:
                    if target is source:
                        continue
                    target_apps = list(target.foreign_apps or [])
                    needs_app = app_id != target.index and app_id not in target_apps
                    if count(target) + 1 + int(needs_app) > max_refs:
                        continue
                    if needs_app:
                        target_apps.append(app_id)
                        target.foreign_apps = target_apps
                    target_index = (0 if app_id == target.index
                                    else target.foreign_apps.index(app_id) + 1)
                    target.boxes = list(target.boxes or []) + [
                        BoxReference(target_index, box.name)]
                    source.boxes.remove(box)
                    moved = True
                    break
                if moved:
                    break
            if not moved:
                break


def _group_resource_fingerprint(atc: AtomicTransactionComposer):
    """Stable shape used to detect progress across partial populate passes."""
    out = []
    for item in atc.txn_list:
        txn = item.txn
        if not isinstance(txn, ApplicationCallTxn):
            continue
        out.append((
            txn.index,
            tuple(txn.accounts or []),
            tuple(txn.foreign_apps or []),
            tuple(txn.foreign_assets or []),
            tuple((box.app_index, bytes(box.name)) for box in txn.boxes or []),
        ))
    return tuple(out)


def _populate_group_resources_progressively(
        atc: AtomicTransactionComposer, algod, label: str,
        max_passes: int = 8) -> AtomicTransactionComposer:
    """Discover resources to a fixed point on one pooled transaction group.

    A simulate pass can add the resources reached so far and then raise on a
    later budget/resource boundary.  Reusing the mutated group lets the next
    pass get farther; rebuilding from scratch repeats the same partial result.
    """
    global _LAST_POPULATE_ERROR
    previous = None
    for _ in range(max_passes):
        try:
            atc = au.populate_app_call_resources(atc, algod)
            _rebalance_group_app_references(atc)
            return atc
        except Exception as exc:
            _LAST_POPULATE_ERROR = f"{label}: {exc}"
            _rebalance_group_app_references(atc)
            current = _group_resource_fingerprint(atc)
            if current == previous:
                break
            previous = current
    return atc


@dataclass
class Result:
    abi_return: Any = None
    logs: list[bytes] = field(default_factory=list)
    reverted: bool = False
    revert_data: bytes = b""
    revert_reason: Reverted | ErrorString | Panic | RawRevert | None = None
    raw_response: Any = None  # algosdk return for tests that need the raw bytes
    fail_message: str = ""
    # The approval program of the application that failed, when simulate shows it (created in the group, or read from
    # the ledger): it names the failing assert of a program the harness did not deploy (failed_check).
    failing_program: bytes | None = None

    def __post_init__(self):
        # A reverted call has abi_return=None, so a test doing as_int(r.abi_return)
        # fails with "can't coerce NoneType" and hides the revert entirely. Record
        # the reason so as_int can name the real cause (see values.last_revert).
        if self.reverted:
            import framework.values as _v

            # An empty RawRevert carries no information — prefer the AVM message,
            # which names the failing pc/opcodes.
            reason = str(self.revert_reason or "")
            if not self.revert_data and self.fail_message:
                reason = self.fail_message
            _v._LAST_REVERT = reason or "<no reason captured>"

    @property
    def failure(self) -> str | None:
        """What failed, for a test that allowed either outcome and has to say which failure it means: "revert" (the
        program itself: the contract's own failure, or an AVM trap on a value), one of avm_errors.PLATFORM_CLASSES,
        or "unknown" (a client or node error). None when the call succeeded."""
        return failure_class(self.fail_message) if self.reverted else None

    @property
    def failed_check(self) -> str | None:
        """The message of the assert the program failed at, from its ARC-56 (see avm_errors.failed_check)."""
        return failed_check(self.fail_message, self.failing_program) if self.reverted else None


def _record_expected_revert(result: Result, what: str) -> None:
    """With PUYASOL_RECORD_REVERTS=<file>, one JSON line per expected revert: what stopped the program."""
    path = os.environ.get("PUYASOL_RECORD_REVERTS")
    if not path:
        return
    import json
    from .avm_errors import error_kind_text, failing_program
    kind = error_kind_text(result.fail_message).split("details:")[0].strip()
    import traceback
    # The test's own line: the outermost frame in a test file (a helper or lambda in the test file is inside it).
    site = next((f"{frame.filename}:{frame.lineno}" for frame in traceback.extract_stack()
                 if "/framework/" not in frame.filename and "/tests/" in frame.filename
                 and "site-packages" not in frame.filename), None)
    with open(path, "a") as out:
        out.write(json.dumps({"test": os.environ.get("PYTEST_CURRENT_TEST", "").split(" ")[0], "call": what,
                              "site": site,
                              "kind": kind[-160:], "check": result.failed_check,
                              "program": failing_program(result.fail_message),
                              "data": result.revert_data.hex()}) + "\n")


class CallError(Exception):
    """Raised when a call fails for non-revert reasons (no method, bad sig, etc.)."""


class UnexpectedRevert(AssertionError):
    """A call reverted without expect_revert=True or allow_revert=True."""


class UnexpectedSuccess(AssertionError):
    """A call with expect_revert=True did not revert."""


class WrongFailure(AssertionError):
    """A call that was expected to revert failed on something else (a fee, a balance, a platform limit), or a
    call that names a platform failure failed on another one."""


def _expected_classes(expect_revert) -> tuple:
    """What `expect_revert` accepts: True is a failure of the program itself ("revert": the contract's own, or an
    AVM trap on a value); a string or a tuple of strings names the platform failures the test is about
    (avm_errors.PLATFORM_CLASSES), and "revert" may be listed among them; framework.revert expectations
    (Panic, ErrorString, RawRevert, Check, Trap) name what the program must have failed on."""
    if expect_revert is True:
        return ("revert",)
    return (expect_revert,) if isinstance(expect_revert, (str,) + EXPECTATIONS) else tuple(expect_revert)


def _reject_unexpected_revert(result: Result, what: str,
                              expect_revert, allow_revert: bool) -> Result:
    if result.reverted and not (expect_revert or allow_revert):
        reason = (result.fail_message or str(result.revert_reason or "")
                  or result.revert_data.hex() or "<no reason captured>")
        raise UnexpectedRevert(f"{what} reverted: {reason}")
    if expect_revert and not result.reverted:
        raise UnexpectedSuccess(f"{what} was expected to revert but succeeded")
    if expect_revert:
        _record_expected_revert(result, what)
        found, wanted = failure_class(result.fail_message), _expected_classes(expect_revert)
        named = expectations(expect_revert)
        classes = tuple(item for item in wanted if isinstance(item, str))
        if named is not None:
            if not (found in classes or any(expectation.accepts(result) for expectation in named)):
                raise WrongFailure(f"{what} was expected to fail on {' or '.join(map(str, named + classes))} but "
                                   f"failed on {failed_on(result)}")
        elif found not in wanted:
            raise WrongFailure(f"{what} was expected to fail on {' or '.join(wanted)} but failed on {found}: "
                               f"{result.fail_message or '<no message>'}")
    return result


def _resolve_method(app_spec, sig: str):
    """Find an ABI method matching the Solidity-style signature.

    Accepts:
      "f()"
      "f(uint256)"
      "f(uint256,uint256)"
    Returns the matching ABI Method, or None if not found.
    """
    base_name = sig.split("(")[0]
    has_paren = "(" in sig
    target_inner = _extract_inner_args(sig) if has_paren else ""

    target_norm = _normalize_sol_inner(target_inner)
    for m in app_spec.methods:
        if m.name != base_name:
            continue
        abi_m = m.to_abi_method()
        abi_inner = _extract_inner_args(abi_m.get_signature())
        if _normalize_arc4_inner(abi_inner) == target_norm:
            return abi_m
    candidates = [m for m in app_spec.methods if m.name == base_name]
    if len(candidates) == 1:
        return candidates[0].to_abi_method()

    # OVERLOADS: exact type-matching above can fail because puya-sol PROMOTES
    # signed types in the ARC-4 signature (Solidity `int16` -> arc4 `uint64` param
    # / `uint256` return) — a mapping `_sol_token_to_arc4` does not model. The
    # single-candidate fallback rescues non-overloaded methods, but an OVERLOADED
    # signed method resolved to None, and the caller then submitted a SYNTHETIC
    # selector that hit the router's `err` — a resolution failure masquerading as a
    # contract REVERT, i.e. a phantom "compiler bug". (A fuzzer reported
    # exactly this on inheritance/super_overload mutants; the compiler was correct.)
    # Overloads differ by ARITY in practice, so disambiguate on arg count.
    if has_paren:
        want_args = _split_top_level(target_inner) if target_inner.strip() else []
        by_arity = [m for m in candidates if len(m.to_abi_method().args) == len(want_args)]
        if len(by_arity) == 1:
            return by_arity[0].to_abi_method()
        # Still ambiguous (e.g. deposit(address,int240) vs deposit(address,bool)):
        # match each arg by CATEGORY (integer / bool / address / bytes / tuple),
        # which survives the signed->unsigned promotion the exact matcher trips on.
        if len(by_arity) > 1:
            want_cats = [_type_category(t) for t in want_args]
            by_cat = [
                m for m in by_arity
                if [_type_category(str(a.type)) for a in m.to_abi_method().args] == want_cats
            ]
            if len(by_cat) == 1:
                return by_cat[0].to_abi_method()
    return None


def _type_category(t: str) -> str:
    """Broad type category, ignoring sign/width — for overload resolution that
    must survive puya-sol's signed->unsigned ARC-4 promotion."""
    t = t.strip()
    if t.startswith("("):
        return "tuple"
    if t.endswith("]"):
        return "array"
    if t == "bool":
        return "bool"
    if t == "address":
        return "address"
    if t == "string" or t.startswith("byte") or t.startswith("bytes"):
        return "bytes"
    if t.startswith(("uint", "int", "ufixed", "fixed")):
        return "integer"
    return t


def _extract_inner_args(method_sig: str) -> str:
    """Extract the first balanced-paren group from a method signature.

    ARC4 signatures with tuple returns look like
    `f(uint256[][])(uint256,uint256,uint256)`, so we need balanced-paren
    matching rather than a simple `rindex(')')`.
    """
    i = method_sig.find("(")
    if i < 0:
        return ""
    depth = 0
    for j in range(i, len(method_sig)):
        c = method_sig[j]
        if c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                return method_sig[i + 1 : j]
    return method_sig[i + 1 :]


_SOL_TO_ARC4_SCALAR = {
    "bool": "bool",
    "address": "address",
    "string": "string",
    "bytes": "byte[]",
}
for _n in range(1, 33):
    _SOL_TO_ARC4_SCALAR[f"bytes{_n}"] = f"byte[{_n}]"
for _n in (8, 16, 32, 64, 128, 256):
    _SOL_TO_ARC4_SCALAR[f"uint{_n}"] = f"uint{_n}"
    _SOL_TO_ARC4_SCALAR[f"int{_n}"] = f"int{_n}"


def _normalize_sol_inner(s: str) -> str:
    return _normalize_inner(s, _sol_token_to_arc4)


def _normalize_arc4_inner(s: str) -> str:
    return _normalize_inner(s, lambda t: t)


def _normalize_inner(s: str, token_map):
    tokens = _split_top_level(s)
    return ",".join(_normalize_one(t, token_map) for t in tokens)


def _normalize_one(t: str, token_map) -> str:
    t = t.strip()
    if not t:
        return t
    if t.startswith("("):
        depth = 0
        for i, c in enumerate(t):
            if c == "(":
                depth += 1
            elif c == ")":
                depth -= 1
                if depth == 0:
                    inner = t[1:i]
                    rest = t[i + 1 :]
                    return "(" + _normalize_inner(inner, token_map) + ")" + rest
        return t
    if "[" in t:
        base, _, suffix = t.partition("[")
        return _normalize_one(base, token_map) + "[" + suffix
    return token_map(t)


def _sol_token_to_arc4(t: str) -> str:
    return _SOL_TO_ARC4_SCALAR.get(t, t)


def _split_top_level(s: str) -> list[str]:
    out, depth, buf = [], 0, []
    for ch in s:
        if ch in "([":
            depth += 1
        elif ch in ")]":
            depth -= 1
        if ch == "," and depth == 0:
            out.append("".join(buf).strip())
            buf = []
        else:
            buf.append(ch)
    if buf:
        out.append("".join(buf).strip())
    return out


def call(localnet, app, sig: str, args: tuple = (), *,
         expect_revert: bool | str | tuple = False, allow_revert: bool = False, simulate: bool = False,
         **options) -> Result:
    """Call a Solidity ABI method; an unexpected revert raises UnexpectedRevert.

    expect_revert=True simulates a call that must revert: a failure of the program itself (the contract's
    `assert` or `err`, a rejecting approval program, an AVM trap on a value). A fee shortfall, a balance, a budget
    or another platform limit is not a revert and raises WrongFailure; a test about such a limit names it,
    `expect_revert="self-call"` or a tuple of names (avm_errors.PLATFORM_CLASSES, and "revert").
    allow_revert=True submits a call that may revert and leaves result.reverted to the caller;
    simulate=True simulates and leaves either outcome to the caller.
    Other options: see _unchecked_call.
    """
    result = _unchecked_call(localnet, app, sig, args, expect_revert=expect_revert or simulate, **options)
    return _reject_unexpected_revert(result, sig, expect_revert, allow_revert or simulate)


def _unchecked_call(
    localnet,
    app,
    sig: str,
    args: tuple = (),
    *,
    payment_wei: int = 0,
    expect_revert: bool = False,
    extra_fee: int = 0,
    extra_apps: list[int] | None = None,
    extra_accounts: list[str] | None = None,
    boxes: list[tuple[int, bytes]] | None = None,
    budget_pool: int = 0,
) -> Result:
    """Call a Solidity ABI method on a deployed app.

    payment_wei: prepend a payment txn of this amount to the app address.
        Mirrors `msg.value` (in microAlgos on AVM).
    expect_revert: if True, the call is simulated (not submitted) so we
        can capture revert details from the failing txn's logs/message.
    extra_fee: additional flat fee (microAlgos) on top of the default
        2× min-fee for the app call.
    budget_pool: prepend N dummy budget-helper app calls to the group,
        each adding 700 to the group's pooled opcode budget. Use
        when the call is known to exceed the default 700-op budget by a
        large margin (auto-retry handles smaller overshoots).

    Method lookup:
      1. exact name + ARC4-normalized signature
      2. unique name fallback
      3. else CallError (also under expect_revert).
    """
    global _LAST_POPULATE_ERROR, _LAST_POOL_EXEC_ERROR
    _LAST_POPULATE_ERROR = _LAST_POOL_EXEC_ERROR = ""  # per-call: a stale value would mislabel this failure
    algod = localnet.algod
    sender = localnet.account.address
    # An account may carry its own TransactionSigner (xchain LogicSig sender
    # accounts in the chainwide replay); ed25519 accounts fall through.
    signer = (getattr(localnet.account, "signer", None)
              or AccountTransactionSigner(localnet.account.private_key))

    abi_method = _resolve_method(app.app_spec, sig)
    if abi_method is None:
        # Even under expect_revert: any unknown selector reverts, so a typo'd or
        # removed method would pass. Probe routability with call_raw instead.
        raise CallError(f"method not found in app_spec: {sig}")

    encoded_args = _encode_args(abi_method, args)
    txn = dict(algod=algod, localnet=localnet, app=app, sender=sender, signer=signer, abi_method=abi_method,
               encoded_args=encoded_args, payment_wei=payment_wei, extra_apps=extra_apps,
               extra_accounts=extra_accounts, boxes=boxes)

    def rebuild(fee_bump: int = 0):
        return _build_atc(**txn, extra_fee=extra_fee + fee_bump)

    def execute_populated(atc, label: str) -> Result:
        """Populate resources (a failure is remembered, not raised), then submit."""
        global _LAST_POPULATE_ERROR
        try:
            atc = au.populate_app_call_resources(atc, algod)
        except Exception as pe:
            _LAST_POPULATE_ERROR = f"{label}: {pe}"
        resp = atc.execute(algod, wait_rounds=4)
        abi_return = resp.abi_results[-1].return_value if resp.abi_results else None
        return Result(abi_return=abi_return, logs=_collect_logs(resp, algod), raw_response=resp)

    # If caller pre-allocated a budget pool, use the retry helper directly.
    if budget_pool > 0:
        result = _retry_with_budget_pool(**txn, extra_fee=extra_fee,
                                         pool_size=budget_pool)
        if result is not None:
            return result
        # Fall through to plain call if pool execution failed.

    if expect_revert:
        return _simulate_settled(algod, rebuild)[0]

    atc = rebuild()

    # populate_app_call_resources costs a full SIMULATE round-trip per call, and
    # most calls need no extra resources. Populate only when the caller passed
    # explicit resources or this app previously proved to need auto-discovery
    # (box-backed storage, inner app calls); otherwise submit optimistically and
    # retry once WITH population on failure — a rejected txn commits nothing, so
    # the retry is safe, and success adds the app to the memo so later calls on
    # it skip the failed probe.
    populated = bool(boxes or extra_apps or extra_accounts) or app.app_id in _needs_populate
    if populated:
        try:
            atc = au.populate_app_call_resources(atc, algod)
        except Exception as pe:
            _LAST_POPULATE_ERROR = f"populate: {pe}"

    try:
        resp = atc.execute(algod, wait_rounds=4)
        abi_return = resp.abi_results[-1].return_value if resp.abi_results else None
        logs = _collect_logs(resp, algod)
        return Result(abi_return=abi_return, logs=logs, raw_response=resp)
    except Exception as e:
        if not populated:
            try:
                result = execute_populated(rebuild(), "retry-populate")
                _needs_populate.add(app.app_id)
                return result
            except Exception as e2:
                e = e2  # genuine failure — flow into budget/revert handling below

        # Budget-exhausted? Retry with a pool of dummy helper-app calls in
        # the same group (each app call adds 700 to the pooled budget).
        if _is_budget_error(e) or _is_resource_error(e):
            for _amp in _AMPLIFY_TIERS:
                retry_result = _retry_with_budget_pool(**txn,
                                                       extra_fee=extra_fee, amplify=_amp)
                if retry_result is not None:
                    return retry_result

        # Min-balance shortfall (4-ALGO child grants + created-app
        # params MBR ratchet the creator's account): top up and retry once.
        if topup_min_balance(algod, localnet, e):
            try:
                return execute_populated(rebuild(), "minbal-populate")
            except Exception as e2:
                e = e2  # flow into the fee/revert handling below

        # Fee shortfall: bump the outer fee by the reported need (+1 mA margin)
        # and resubmit; each retry adds what is still missing (deep inner-txn
        # trees report it level by level).
        # A fee fix can surface a funding shortfall next (deeper inner
        # trees): top up in the same loop.
        bump = 0
        for _ in range(5):
            if topup_min_balance(algod, localnet, e):
                pass
            elif _is_fee_error(e):
                need = fee_shortfall(e)
                bump += 4000 if need is None else need + 1000
            else:
                break
            try:
                return execute_populated(rebuild(bump), "fee-retry-populate")
            except Exception as e2:
                e = e2  # keep the escalated failure for the revert path
        # A fee fix can reveal the group's inner-transaction limit (256) or
        # the call's reference capacity.
        pool_error = ""
        if _is_budget_error(e) or _is_resource_error(e):
            for _amp in _AMPLIFY_TIERS:
                retry_result = _retry_with_budget_pool(**txn,
                                                       extra_fee=extra_fee + bump, amplify=_amp)
                if retry_result is not None:
                    return retry_result
            pool_error = _LAST_POOL_EXEC_ERROR

        # Re-simulate to extract revert info, using a fresh ATC with the fee the retries reached: without it the
        # simulation stops at the fee shortfall, before the failure being diagnosed.
        sim_result = _simulate_settled(algod, lambda more: rebuild(bump + more))[0]
        sim_result.raw_response = str(e)
        # Diagnosability: a test that only asserts on abi_return surfaces this
        # failure as an opaque `as_int(None)` TypeError; the REAL error lives
        # in fail_message. Print it — pytest captures stdout and shows it in
        # the failure report, so -n2 flakes self-diagnose from gate logs.
        print(f"[call] {getattr(abi_method, 'name', '?')} FAILED after retries: "
              f"{str(e)[:300]}")
        # A swallowed populate failure usually holds the REAL error: populate's
        # own simulate hits the genuine program failure, and the unpopulated
        # submit then dies on a MISLEADING resource error ("invalid Box
        # reference" masked a callee arg-length assert for a day).
        if _LAST_POPULATE_ERROR:
            print(f"[call]   populate had failed first: {_LAST_POPULATE_ERROR[:300]}")
        if not sim_result.reverted and not _method_is_readonly(app, abi_method):
            # The SIMULATION succeeds (simulate allows unnamed resources and pooled
            # budget the real txn group can't carry) while the actual submission
            # failed. For a READONLY method that's a legitimate read — nothing to
            # commit. For a MUTATOR it's a FALSE NEGATIVE: a "successful" call that
            # committed nothing (seen as `setLengths(255,0) -> ok` with the array
            # silently unchanged). Surface the submit failure for mutators: the pooled retries' when they ran
            # last, not the first attempt's (a budget error the pool then cured).
            last = pool_error or str(e)
            return Result(reverted=True, fail_message=last, raw_response=last)
        return sim_result


def _method_is_readonly(app, abi_method) -> bool:
    """arc56 `readonly` flag (view/pure) for the resolved method, by signature."""
    try:
        sig = abi_method.get_signature()
        for m in app.app_spec.methods:
            if m.to_abi_method().get_signature() == sig:
                return bool(getattr(m, "readonly", False))
    except Exception:
        pass
    return False


def _pooled_group(algod, localnet, app, sender, signer, *, payment_wei, extra_fee, amplify,
                  creation_quota, pool_size):
    """The budget-pool group before its app call: helper calls, then the payment.

    Returns (atc, sp_call) with sp_call's fee covering the whole group, or None
    when LocalNet has no budget helpers.
    """
    try:
        helper_id = localnet.budget_helper_id
        target_id = localnet.budget_target_id
    except Exception:
        return None

    # The group holds the call, the optional payment, and the helpers, and
    # MAX_GROUP_SIZE is 16. At the default 15 the no-payment case sits exactly
    # on the ceiling, so a `msg.value` payment made it 17 and the composer
    # rejected the whole group — surfacing as "cannot exceed MAX_GROUP_SIZE"
    # and, because the txn then ran on the EVM leg only, as phantom storage
    # divergences downstream. Costs 700 opcodes of headroom on payable calls.
    pool_size = min(pool_size,
                    _MAX_GROUP_SIZE - 1 - (1 if payment_wei > 0 else 0))

    # Each helper call amplifies via _OPUP_DEPTH inner calls to a separate app
    # (+700 budget each), so the group ceiling is pool_size*(1+_OPUP_DEPTH)*700 ≈ 178k ops
    # (15 helpers x 16 inner calls = 240 of the group's 256 inner txns).
    # The outer fee must cover every inner txn too.
    # Two configs (caller tries plain first, amplified second):
    #  - plain:     bare dummies — every ref slot free (15×8=120) for populate
    #               to spread NAMED box refs + duplicates (I/O-heavy calls);
    #               budget ceiling 15×700 ≈ 11k ops.
    #  - amplified: each dummy issues _OPUP_DEPTH inner calls to the target
    #               (+700 each, ceiling ≈ 178k ops) and carries 2 EMPTY box
    #               refs (creation quota for boxes of apps created IN-group —
    #               `new C()`'s __postInit box_create; no named ref can exist
    #               pre-submit). Costs ref slots — hence not the first try.
    # `amplify` is True (full depth) or an explicit depth: a middle depth
    # leaves inner transactions for the call itself (self-call copies).
    opup_depth = _OPUP_DEPTH if amplify is True else int(amplify or 0)
    sp_call = localnet.suggested_params()
    sp_call.flat_fee = True
    # + 16k headroom: the app under test may emit inner txns of its own
    # (`new C()` = create + __postInit) — without this the group
    # is exactly their fees short ("group fee X too small (needs Y more)").
    # The rest of the group's pooled inner-transaction capacity (16 per app
    # call) is the headroom: a call may use all of it.
    inner_left = 16 * (pool_size + 1) - pool_size * opup_depth
    sp_call.fee = (_MIN_TXN_FEE * (pool_size + 2) + extra_fee
                   + _MIN_TXN_FEE * pool_size * opup_depth
                   + max(_MIN_TXN_FEE * inner_left, _INNER_TXN_FEE_HEADROOM))

    atc = AtomicTransactionComposer()
    # Dummies FIRST: pooled budget is sequential — an amplifier's OpUp inner
    # calls only add budget once its txn has EXECUTED, so a main call at index
    # 0 sees just 700×group ≈ 11k no matter the OpUp depth. Helpers up front
    # accrue ≈ pool×depth×700 before the main program runs. The payment stays
    # IMMEDIATELY before the app call (payable check reads gtxns[GroupIndex-1]).
    sp_dummy = localnet.suggested_params()
    sp_dummy.flat_fee = True
    sp_dummy.fee = 0  # paid from sp_call.fee pool
    # The target is named once: a reference on any transaction is available to the whole group (AVM v9+, and the
    # helper is v13), so the other helpers keep all 8 slots for populate. Naming it on each helper spent 15 slots,
    # and a call needing about 120 references then fitted or not depending on the order simulate reported them in.
    for index in range(pool_size):
        atc.add_transaction(
            TransactionWithSigner(
                ApplicationCallTxn(
                    sender=sender, sp=sp_dummy, index=helper_id,
                    on_complete=OnComplete.NoOpOC, note=os.urandom(8),
                    app_args=[opup_depth.to_bytes(8, "big")] if amplify else None,
                    foreign_apps=[target_id] if amplify and index == 0 else None,
                    boxes=[(0, b"")] * 2 if creation_quota else None,
                ),
                signer,
            )
        )

    if payment_wei > 0:
        sp_pay = localnet.suggested_params()
        sp_pay.flat_fee = True
        sp_pay.fee = 1000
        atc.add_transaction(
            TransactionWithSigner(
                PaymentTxn(sender, sp_pay, app.app_addr, payment_wei, note=os.urandom(8)), signer
            )
        )

    return atc, sp_call


def _retry_with_budget_pool(
    *,
    algod, localnet, app, sender, signer, abi_method, encoded_args,
    payment_wei, extra_fee, extra_apps, extra_accounts, boxes,
    pool_size: int = 15,
    amplify: bool = False,
):
    """Retry the call with `pool_size` dummy budget-helper calls in the same group.

    Each helper call at min-fee contributes 700 extra opcode budget. With
    pool_size=15 we get 15 × 700 ≈ 10,500 extra opcodes — enough for most
    EVM-translated arithmetic-heavy contracts.

    Returns a Result on success, None if retry also failed (caller falls
    back to the simulate path so the failure detail surfaces).
    """
    group = _pooled_group(algod, localnet, app, sender, signer, payment_wei=payment_wei,
                          extra_fee=extra_fee, amplify=amplify, creation_quota=amplify,
                          pool_size=pool_size)
    if group is None:
        return None
    atc, sp_call = group
    atc.add_method_call(
        app_id=app.app_id,
        method=abi_method,
        sender=sender,
        sp=sp_call,
        signer=signer,
        method_args=encoded_args,
        note=claim_note(localnet.account),
        foreign_apps=extra_apps,
        accounts=extra_accounts,
        boxes=boxes,
    )

    atc = _populate_group_resources_progressively(
        atc, algod, "pool-populate")

    try:
        resp = atc.execute(algod, wait_rounds=4)
    except Exception as ee:
        global _LAST_POOL_EXEC_ERROR
        _LAST_POOL_EXEC_ERROR = f"pool-exec: {ee}"
        return None

    abi_return = resp.abi_results[-1].return_value if resp.abi_results else None
    logs = _collect_logs(resp, algod)
    return Result(abi_return=abi_return, logs=logs, raw_response=resp)


def _raw_pool_execute(
    algod, localnet, app, sender, signer, *,
    app_args, payment_wei, extra_fee, amplify, creation_quota=False,
    pool_size=15,
):
    """Raw-call twin of _retry_with_budget_pool (plain round spreads refs,
    amplified round adds budget; creation quota on request).
    Returns a Result on success, None when this round also failed."""
    group = _pooled_group(algod, localnet, app, sender, signer, payment_wei=payment_wei,
                          extra_fee=extra_fee, amplify=amplify, creation_quota=creation_quota,
                          pool_size=pool_size)
    if group is None:
        return None
    atc, sp_call = group
    atc.add_transaction(TransactionWithSigner(
        ApplicationCallTxn(
            sender=sender, sp=sp_call, index=app.app_id,
            on_complete=OnComplete.NoOpOC, app_args=app_args,
            note=claim_note(localnet.account)),
        signer))
    global _LAST_POOL_EXEC_ERROR
    atc = _populate_group_resources_progressively(
        atc, algod, "raw-pool-populate")
    try:
        resp = atc.execute(algod, wait_rounds=4)
        return Result(logs=_collect_logs(resp, algod), raw_response=resp)
    except Exception as ee:
        _LAST_POOL_EXEC_ERROR = f"raw-pool-exec: {ee}"
        return None


def call_raw(localnet, app, selector: bytes | None, *,
             expect_revert: bool | str | tuple = False, allow_revert: bool = False, simulate: bool = False,
             **options) -> Result:
    """Raw-selector call with call()'s revert rule; options: see _unchecked_call_raw."""
    result = _unchecked_call_raw(localnet, app, selector, expect_revert=expect_revert or simulate, **options)
    what = "bare call" if selector is None else f"raw call 0x{selector.hex()}"
    return _reject_unexpected_revert(result, what, expect_revert, allow_revert or simulate)


def _unchecked_call_raw(
    localnet,
    app,
    selector: bytes | None,
    *,
    extra_args: tuple = (),
    payment_wei: int = 0,
    expect_revert: bool = False,
    extra_fee: int = 0,
    budget_pool: int = 0,
) -> Result:
    """Call an app with a raw 4-byte selector (bypasses ABI method dispatch).

    Use for: fallback dispatch tests, allowNonExistingFunctions cases,
    or hand-crafted calldata where you control the byte layout.

    Pass selector=None to make a bare call (NumAppArgs == 0). The
    AVM-side router treats this as the receive()/fallback() entry path.
    """
    algod = localnet.algod
    sender = localnet.account.address
    # An account may carry its own TransactionSigner (xchain LogicSig sender
    # accounts in the chainwide replay); ed25519 accounts fall through.
    signer = (getattr(localnet.account, "signer", None)
              or AccountTransactionSigner(localnet.account.private_key))
    global _LAST_POOL_EXEC_ERROR
    _LAST_POOL_EXEC_ERROR = ""  # per-call, as in the ABI path
    if budget_pool > 0 and not expect_revert:
        app_args = ((list(extra_args) or None) if selector is None
                    else [selector] + list(extra_args))
        # Match the ABI-call path's two-tier OpUp strategy deterministically.
        # A caller that explicitly asks for a budget pool has already told us
        # the raw route may be expensive; waiting for a subsequent plain-call
        # exception to be classified before trying amplification loses valid
        # calls when resource population wraps the budget error.
        # Compute amplification and box-creation quota are independent
        # resources.  Keeping empty quota refs off the ordinary amplified tier
        # leaves room under MaxAppTotalTxnReferences for discovered dependency
        # apps and named boxes; a third tier adds quota only when it is needed.
        for amplify, creation_quota in (
                (False, False), (True, False), (True, True)):
            pooled = _raw_pool_execute(
                algod, localnet, app, sender, signer,
                app_args=app_args, payment_wei=payment_wei,
                extra_fee=extra_fee, amplify=amplify,
                creation_quota=creation_quota,
                pool_size=budget_pool)
            if pooled is not None:
                return pooled
        if os.environ.get("CHD_TAPE_DEBUG"):
            detail = (f"{_LAST_POPULATE_ERROR}; "
                      f"{_LAST_POOL_EXEC_ERROR}")
            print(f"[raw-call] proactive pools failed: {detail[:300]}")
    return _raw_call_inner(
        algod, app, sender, signer, selector,
        extra_args=extra_args, payment_wei=payment_wei,
        extra_fee=extra_fee, expect_revert=expect_revert,
        localnet=localnet,
    )


def _raw_call_inner(
    algod, app, sender, signer, selector: bytes | None, *,
    extra_args: tuple, payment_wei: int,
    extra_fee: int, expect_revert: bool,
    localnet,
) -> Result:
    sp = localnet.suggested_params()
    sp.flat_fee = True
    sp.fee = 2000 + extra_fee

    # selector=None means a bare call with no app_args (NumAppArgs == 0)
    # — used to invoke Solidity `receive()`/`fallback()` dispatch.
    if selector is None:
        app_args = list(extra_args) or None
    else:
        app_args = [selector] + list(extra_args)
    txns = []
    if payment_wei > 0:
        sp_pay = localnet.suggested_params()
        sp_pay.flat_fee = True
        sp_pay.fee = 1000
        txns.append(
            TransactionWithSigner(
                PaymentTxn(sender, sp_pay, app.app_addr, payment_wei, note=os.urandom(8)), signer
            )
        )
    app_txn = ApplicationCallTxn(
        sender=sender,
        sp=sp,
        index=app.app_id,
        on_complete=OnComplete.NoOpOC,
        app_args=app_args,
        note=claim_note(localnet.account) if localnet is not None else os.urandom(8),
    )
    txns.append(TransactionWithSigner(app_txn, signer))

    def _new_atc(fee_bump: int = 0):
        # Fresh copies: executing a composer stamps the group ID onto its
        # txns, and a stamped txn can't join another composer (payment+call).
        a = AtomicTransactionComposer()
        for t in txns:
            txn = deepcopy(t.txn)
            txn.group = None
            if t is txns[-1]:
                txn.fee += fee_bump  # the application call pools the fees of its inner transactions
            a.add_transaction(TransactionWithSigner(txn, t.signer))
        return a

    if expect_revert:
        return _simulate_settled(algod, _new_atc)[0]
    # Same optimistic-populate strategy as the ABI path: skip the per-call
    # populate SIMULATE unless this app is known to need resource discovery;
    # on failure retry once populated (fallback contracts with boxes).
    global _LAST_POPULATE_ERROR
    populated = app.app_id in _needs_populate
    try:
        atc = _new_atc()
        if populated:
            try:
                atc = au.populate_app_call_resources(atc, algod)
            except Exception as pe:
                _LAST_POPULATE_ERROR = f"raw-populate: {pe}"
        resp = atc.execute(algod, wait_rounds=4)
        return Result(logs=_collect_logs(resp, algod), raw_response=resp)
    except Exception as e:
        pool_error = ""
        if not populated:
            try:
                retry_atc = au.populate_app_call_resources(_new_atc(), algod)
                resp = retry_atc.execute(algod, wait_rounds=4)
                _needs_populate.add(app.app_id)
                return Result(logs=_collect_logs(resp, algod), raw_response=resp)
            except Exception as e2:
                e = e2
        # Budget/resource shortfall: same two-round dummy pool as the ABI
        # path (plain = max ref spread, amplified = opcode budget + creation
        # quota). Raw fallback calls WRITE boxes too — without this a
        # `fallback() { savedData = msg.data; }` lost its write.
        # A fee shortfall too: the pooled fee covers the group's whole inner
        # transaction capacity (self-calls run through copies).
        if localnet is not None and (_is_budget_error(e) or _is_resource_error(e) or _is_fee_error(e)):
            for _amp, _quota in (
                    (False, False), (True, False), (True, True)):
                pooled = _raw_pool_execute(
                    algod, localnet, app, sender, signer,
                    app_args=app_args, payment_wei=payment_wei,
                    extra_fee=extra_fee, amplify=_amp,
                    creation_quota=_quota)
                if pooled is not None:
                    _needs_populate.add(app.app_id)
                    return pooled
            pool_error = _LAST_POOL_EXEC_ERROR
            if os.environ.get("CHD_TAPE_DEBUG"):
                detail = (f"{_LAST_POPULATE_ERROR}; "
                          f"{_LAST_POOL_EXEC_ERROR}")
                print(f"[raw-call] retry pools failed: {detail[:300]}")
        sim_result = _simulate_settled(algod, _new_atc)[0]
        sim_result.raw_response = str(e)
        if not sim_result.reverted:
            # The SIMULATE succeeds (unnamed resources + pooled budget the real
            # group didn't carry) while the submit failed. Raw calls exist to
            # exercise fallback/receive dispatch, which almost always WRITES —
            # reporting success here silently drops the write (the ABI path
            # gained this honesty check long ago; this twin never did).
            # The pooled retries ran last: their failure, when there is one, is the one to report, not the
            # first attempt's (a budget error the pool then cured).
            last = pool_error or str(e)
            return Result(reverted=True, fail_message=last, raw_response=last)
        return sim_result


def _build_atc(
    *,
    algod,
    localnet,
    app,
    sender,
    signer,
    abi_method,
    encoded_args,
    payment_wei,
    extra_fee,
    extra_apps,
    extra_accounts,
    boxes,
):
    atc = AtomicTransactionComposer()
    if payment_wei > 0:
        sp_pay = localnet.suggested_params()
        sp_pay.flat_fee = True
        sp_pay.fee = 1000
        atc.add_transaction(
            TransactionWithSigner(
                PaymentTxn(sender, sp_pay, app.app_addr, payment_wei, note=os.urandom(8)), signer
            )
        )
    sp_call = localnet.suggested_params()
    sp_call.flat_fee = True
    # Default fee = 5× min — enough headroom for puya-emitted opup itxns and
    # most inner-contract creation/call patterns. Tests can override via
    # `extra_fee=`.
    sp_call.fee = 5000 + extra_fee
    atc.add_method_call(
        app_id=app.app_id,
        method=abi_method,
        sender=sender,
        sp=sp_call,
        signer=signer,
        method_args=encoded_args,
        note=claim_note(localnet.account),
        foreign_apps=extra_apps,
        accounts=extra_accounts,
        boxes=boxes,
    )
    return atc


# ── EVM ABI decoder for the isoltest raw-words calling convention ──────────
# Upstream isoltest fixtures spell a call as the raw EVM calldata tail — N
# 32-byte words — e.g. `f(uint256,bytes,uint256): 7, 0x60, 8, 2, 0`. The EVM
# receives those bytes and ABI-DECODES them into typed params; our AVM contract
# likewise receives the decoded params (which puya re-encodes canonically). So
# to call the AVM faithfully we must EVM-decode the words into Python values and
# hand THOSE to algosdk (which ARC4-encodes them for the app). algosdk's own
# decoder is ARC4, not EVM ABI (dynamic layouts differ), so we decode here.

def _parse_abi_type(s: str):
    """Parse an ABI type string into a small tree. Tuples: (uint256,bytes).
    algosdk normalizes Solidity `bytes`→`byte[]` and `bytesN`→`byte[N]`."""
    s = s.strip()
    if s == "byte[]":
        return ("bytes",)
    if s in ("byte", "byte[1]"):
        return ("bytesN", 1)
    if s.startswith("byte[") and s.endswith("]") and s[5:-1].isdigit():
        return ("bytesN", int(s[5:-1]))
    if s.endswith("]"):
        i = s.rindex("[")
        inner, dim = s[:i], s[i + 1 : -1]
        elem = _parse_abi_type(inner)
        return ("sarray", elem, int(dim)) if dim else ("darray", elem)
    if s.startswith("(") and s.endswith(")"):
        return ("tuple", _split_tuple(s[1:-1]))
    if s in ("bytes", "byte[]"):
        return ("bytes",)
    if s == "string":
        return ("string",)
    if s == "bool":
        return ("bool",)
    if s == "address":
        return ("address",)
    if s.startswith("uint") or s.startswith("int"):
        return ("uint" if s.startswith("uint") else "sint", int(s[s.index("t") + 1 :] or 256))
    if s.startswith("bytes"):
        return ("bytesN", int(s[5:]))
    raise ValueError(f"unhandled ABI type {s!r}")


def _split_tuple(s: str) -> list:
    """Split a tuple body on top-level commas (respecting nested parens)."""
    out, depth, cur = [], 0, ""
    for ch in s:
        if ch == "," and depth == 0:
            out.append(_parse_abi_type(cur)); cur = ""; continue
        if ch in "([":
            depth += 1
        elif ch in ")]":
            depth -= 1
        cur += ch
    if cur.strip():
        out.append(_parse_abi_type(cur))
    return out


def _evm_is_dynamic(t) -> bool:
    k = t[0]
    if k in ("bytes", "string", "darray"):
        return True
    if k == "sarray":
        return _evm_is_dynamic(t[1])
    if k == "tuple":
        return any(_evm_is_dynamic(c) for c in t[1])
    return False


def _evm_head_words(t) -> int:
    """32-byte words this type occupies in the head (1 pointer if dynamic)."""
    if _evm_is_dynamic(t):
        return 1
    if t[0] == "sarray":
        return t[2] * _evm_head_words(t[1])
    if t[0] == "tuple":
        return sum(_evm_head_words(c) for c in t[1])
    return 1


def _evm_decode(t, blob: bytes, base: int):
    """Decode a value of type t whose head starts at blob[base:]."""
    k = t[0]
    if k in ("uint", "sint"):
        v = int.from_bytes(blob[base : base + 32], "big")
        if k == "sint" and v >= 1 << (t[1] - 1):
            v -= 1 << t[1]
        return v
    if k == "bool":
        return bool(int.from_bytes(blob[base : base + 32], "big"))
    if k == "address":
        # AVM account = 32-byte address (a public key, or a hash for apps and
        # LogicSigs); raw-word fixtures spell addresses as
        # small ints (EVM word = uint160 right-aligned). Hand algosdk the 32-byte
        # BE form (its address codec rejects bare ints) — matches the contract-side
        # address(uint160(x)) convention used across the suite.
        return blob[base : base + 32]
    if k == "bytesN":
        return list(blob[base : base + t[1]])
    if k == "tuple":
        vals, cur = [], base
        for c in t[1]:
            if _evm_is_dynamic(c):
                off = int.from_bytes(blob[cur : cur + 32], "big")
                vals.append(_evm_decode(c, blob[base:], off))
            else:
                vals.append(_evm_decode(c, blob, cur))
            cur += 32 * _evm_head_words(c)
        return vals
    if k == "sarray":
        elem, n = t[1], t[2]
        vals, cur = [], base
        for _ in range(n):
            if _evm_is_dynamic(elem):
                off = int.from_bytes(blob[cur : cur + 32], "big")
                vals.append(_evm_decode(elem, blob[base:], off))
            else:
                vals.append(_evm_decode(elem, blob, cur))
            cur += 32 * _evm_head_words(elem)
        return vals
    # dynamic: length word then payload, all relative to `base`
    ln = int.from_bytes(blob[base : base + 32], "big")
    body = base + 32
    if k in ("bytes", "string"):
        raw = blob[body : body + ln]
        return raw.decode() if k == "string" else list(raw)
    if k == "darray":
        elem = t[1]
        vals, cur = [], body
        for _ in range(ln):
            if _evm_is_dynamic(elem):
                off = int.from_bytes(blob[cur : cur + 32], "big")
                vals.append(_evm_decode(elem, blob[body:], off))
            else:
                vals.append(_evm_decode(elem, blob, cur))
            cur += 32 * _evm_head_words(elem)
        return vals
    raise ValueError(f"unhandled decode {t}")


def _looks_like_raw_words(abi_method, args) -> bool:
    """True when args are the isoltest raw EVM calldata words rather than typed
    values: all bare ints, and the signature isn't a plain list of single-word
    scalars matched 1:1 (which is an ordinary typed call)."""
    if not args or not all(isinstance(a, int) and not isinstance(a, bool) for a in args):
        return False
    types = [_parse_abi_type(str(a.type)) for a in abi_method.args]
    all_scalar = all(not _evm_is_dynamic(t) and _evm_head_words(t) == 1 for t in types)
    return not (all_scalar and len(args) == len(types))


def _decode_raw_words(abi_method, args) -> list:
    """EVM-decode raw calldata words into per-param Python values for algosdk."""
    blob = b"".join(int(a).to_bytes(32, "big") for a in args)
    tup = ("tuple", [_parse_abi_type(str(a.type)) for a in abi_method.args])
    return _evm_decode(tup, blob, 0)


def _encode_args(abi_method, args: tuple) -> list:
    """Forward args verbatim. One algosdk quirk: byte arrays must come in
    as `list[int]`, not `bytes`. Convert that one shape; everything else
    is the test's responsibility — use the helpers in `framework.values`
    (or pass the right Python type for the ABI signature).

    isoltest words convention: upstream fixtures call `f(bytes)` with the
    raw EVM calldata tail spelled as N 32-byte words (`f(bytes): 0x20,
    0xA0, ...`). When the method takes exactly one `byte[]` param and the
    test passed multiple bare ints, pack each into a 32-byte big-endian
    word, then strip the EVM head ([offset][length]) the same way the
    EVM decoder would — the function receives only the payload bytes.
    Falls back to the raw concatenation when the head doesn't parse.

    The general case (multi-param, structs, arrays) goes through the full
    EVM ABI decoder above (_decode_raw_words).
    """
    if (
        len(abi_method.args) == 1
        and str(abi_method.args[0].type) == "byte[]"
        and len(args) > 1
        and all(isinstance(a, int) and not isinstance(a, bool) for a in args)
    ):
        blob = b"".join(int(a).to_bytes(32, "big") for a in args)
        if len(blob) >= 64:
            off = int.from_bytes(blob[:32], "big")
            if off % 32 == 0 and off + 32 <= len(blob):
                ln = int.from_bytes(blob[off : off + 32], "big")
                if off + 32 + ln <= len(blob):
                    return [list(blob[off + 32 : off + 32 + ln])]
        return [list(blob)]

    # General isoltest raw-words convention: multi-param, structs, arrays.
    if _looks_like_raw_words(abi_method, args):
        try:
            return _decode_raw_words(abi_method, args)
        except Exception:
            pass  # not raw words after all — fall through to verbatim forward

    out: list = []
    for spec, val in zip(abi_method.args, args):
        t = str(spec.type)
        if (t == "byte[]" or t.startswith("byte[")) and isinstance(val, (bytes, bytearray)):
            out.append(list(val))
        else:
            out.append(val)
    return out


def _collect_logs(resp, algod=None) -> list[bytes]:
    """Collect confirmed top-level logs from ABI and raw ATC responses.

    Current algosdk ``AtomicTransactionResponse`` objects only expose tx ids
    and ABI results.  Raw calls have no ABI result (and therefore no embedded
    ``tx_info``), so resolve their confirmed transaction info through algod.
    """
    logs: list[bytes] = []
    tx_infos = list(getattr(resp, "tx_info", None) or [])
    if not tx_infos:
        tx_infos.extend(
            result.tx_info
            for result in (getattr(resp, "abi_results", None) or [])
            if getattr(result, "tx_info", None)
        )
    if not tx_infos and algod is not None:
        for tx_id in getattr(resp, "tx_ids", None) or []:
            tx_infos.append(algod.pending_transaction_info(tx_id))
    for tx_info in tx_infos:
        own = [encoding.base64.b64decode(log) for log in tx_info.get("logs", [])]
        delegated = _delegated_logs(tx_info)
        # A delegate copy's events belong to the storage app (EVM logs them at
        # the delegating address). Place them before the caller's return
        # record; their order relative to the caller's own events around the
        # call is not recorded by the AVM.
        if own and own[-1][:4] == _ARC4_RETURN_PREFIX:
            logs.extend(own[:-1] + delegated + own[-1:])
        else:
            logs.extend(own + delegated)
    return logs


_ARC4_RETURN_PREFIX = bytes.fromhex("151f7c75")
_DELEGATE_ENVELOPE = b"pdlg"
_DELEGATE_ENVELOPE_SIZES = (68, 100)  # with the caller's transient tag: 100


def _delegated_logs(tx_info) -> list[bytes]:
    """Events of --delegatable copies run for this transaction's app, in call
    order: inner app calls whose Note is a delegate envelope (and the copies
    those run), without their ARC4 return records."""
    found: list[bytes] = []
    for inner in tx_info.get("inner-txns", []) or []:
        txn = (inner.get("txn") or {}).get("txn") or {}
        note = encoding.base64.b64decode(txn.get("note", "")) if txn.get("note") else b""
        if note[:4] == _DELEGATE_ENVELOPE and len(note) in _DELEGATE_ENVELOPE_SIZES:
            own = [encoding.base64.b64decode(log) for log in inner.get("logs", [])]
            if own and own[-1][:4] == _ARC4_RETURN_PREFIX:
                own = own[:-1]
            found.extend(_delegated_logs(inner) + own)
        # Any other inner call is another application's: its events are its own.
    return found


def _simulate_settled(algod, build) -> tuple[Result, int]:
    """Simulate `build(fee_bump)` until its failure is not a fee shortfall: inner transactions take their fees
    from the outer call, and a call that is expected to revert must reach its revert. Nothing is submitted, so
    a balance is not topped up here: a call that fails on one says so. Returns the result and the fee bump."""
    bump = 0
    result = _simulate_for_revert(algod, build(bump))
    for _ in range(10):
        if not result.reverted or failure_class(result.fail_message) != "fee":
            break
        # algod reports the shortfall one level of inner transactions at a time: double until it settles
        # (ten rounds reach about one Algo, four times a full group's 256 inner transactions).
        need = fee_shortfall(result.fail_message)
        bump += max(4000 if need is None else need + 1000, bump)
        result = _simulate_for_revert(algod, build(bump))
    return result, bump


def _failed_transaction(group: dict) -> dict | None:
    """The result of the transaction a simulated group failed at: `failed-at` is its path, the top-level index and
    then one index per inner-transaction level."""
    path = group.get("failed-at") or []
    if not path:
        return None
    try:
        result = group["txn-results"][path[0]]["txn-result"]
        for index in path[1:]:
            result = result["inner-txns"][index]
    except (IndexError, KeyError, TypeError):
        return None
    return result


def _approval_program(algod, group: dict, failing: dict) -> bytes | None:
    """The approval program of the application a failed transaction called: from the transaction that created it in
    the group, else from the ledger."""
    fields = (failing.get("txn") or {}).get("txn") or {}
    app = fields.get("apid") or failing.get("application-index")
    if not app:
        return None
    created = {}

    def walk(results):
        for result in results or []:
            result_fields = (result.get("txn") or {}).get("txn") or {}
            if result.get("application-index") and result_fields.get("apap"):
                created[result["application-index"]] = result_fields["apap"]
            walk(result.get("inner-txns"))

    walk(entry.get("txn-result") for entry in group.get("txn-results", []))
    if app in created:
        return encoding.base64.b64decode(created[app])
    try:
        return encoding.base64.b64decode(algod.application_info(app)["params"]["approval-program"])
    except Exception:
        return None


def _simulate_for_revert(algod, atc) -> Result:
    """Run the ATC via simulate and return a Result reflecting revert details.

    The Result is .reverted=True if any txn failed. revert_data is taken
    from the failing txn's last log entry (puya-sol's revert path emits
    revert bytes via `log` before raising); revert_reason is classified.
    """
    try:
        sim_req = SimulateRequest(
            txn_groups=[],  # ATC.simulate overwrites this with its own group
            allow_more_logs=True,
            allow_empty_signatures=True,
            allow_unnamed_resources=True,
            extra_opcode_budget=170_000,
        )
        sim_resp = atc.simulate(algod, sim_req)
    except Exception as e:
        return Result(reverted=True, fail_message=str(e)[:2000])

    raw = getattr(sim_resp, "simulate_response", None) or sim_resp
    if isinstance(raw, dict):
        groups = raw.get("txn-groups", [])
        import os as _os
        if _os.environ.get("CHD_TAPE_DEBUG"):
            # dump EVERY log (outer + inner) of the failing group — the tape
            # stub's served answer (151f7c75-prefixed) is only visible here
            import base64 as _b64
            def _walk(tr, depth=0):
                for t in tr or []:
                    txn = (t.get("txn-result") or t).get("txn-results") or None
                    res = t.get("txn-result") or t
                    for lg in (res.get("logs") or []):
                        try:
                            print(f"[sim-log d{depth}] "
                                  + _b64.b64decode(lg).hex()[:100])
                        except Exception:
                            pass
                    _walk(res.get("inner-txns") or [], depth + 1)
            for g in groups:
                _walk(g.get("txn-results") or [])
    else:
        groups = []

    revert_data = b""
    failing_program = None
    fail_msg = ""
    abi_return = None
    logs: list[bytes] = []
    reverted = False
    for g in groups:
        # Group-level failure is where simulate surfaces the reverting txn.
        gmsg = g.get("failure-message", "")
        if gmsg:
            reverted = True
            fail_msg = gmsg
        for tres in g.get("txn-results", []):
            # Per-txn failure-message exists in some response shapes too.
            tmsg = tres.get("failure-message", "")
            if tmsg:
                reverted = True
                fail_msg = tmsg
            txn = tres.get("txn-result", {})
            tlogs = txn.get("logs", []) or []
            decoded_logs = [encoding.base64.b64decode(L) for L in tlogs]
            if decoded_logs:
                logs.extend(decoded_logs)
        # The revert data is the last log of the transaction that failed: simulate's failed-at path, through inner
        # transactions (a revert that a callee's failure carries up); else the last log of the group.
        failing = _failed_transaction(g)
        if reverted and failing is not None and not revert_data:
            failing_logs = failing.get("logs") or []
            if failing_logs:
                revert_data = encoding.base64.b64decode(failing_logs[-1])
            failing_program = _approval_program(algod, g, failing)
        if reverted and logs and not revert_data:
            revert_data = logs[-1]
    # Get ABI return from method_results if not reverted
    if not reverted:
        try:
            mres = sim_resp.abi_results
            if mres:
                abi_return = mres[-1].return_value
        except Exception:
            pass

    reason = classify_revert(revert_data) if reverted else None
    return Result(
        abi_return=abi_return,
        logs=logs,
        reverted=reverted,
        revert_data=revert_data,
        revert_reason=reason,
        fail_message=fail_msg,
        failing_program=failing_program,
    )
