"""LocalNet client wrapper. One client per pytest session.

PUYASOL_ALGOD_PORT / PUYASOL_KMD_PORT point it at another dev-mode node on
localhost (e.g. a private algod container, so a run does not share algokit's
LocalNet with other users of this machine).
"""
from __future__ import annotations

import base64
import hashlib
import os
import re

import algokit_utils as au

# Seconds: algokit_utils 4.2.3 adds the timeout to time.time() (its docstring
# says milliseconds; test_suggested_params_are_cached_in_seconds_and_copied
# pins the unit). Dev mode mines a block per transaction group, so the cached
# first-valid round ages with every worker's traffic, and a transaction is dead
# 1000 rounds after it. Two workers on a warm compile cache reach 284 rounds a
# second, which is 1000 rounds in 3.5 s: with a 5 s timeout a few tests per run
# failed with `txn dead`. 1 s stays inside the window up to 1000 rounds a
# second, and the transactions of one call or deployment still share a fetch.
SUGGESTED_PARAMS_TTL = 1


def leave_first_rounds(algod, sender: str, key: str) -> None:
    """Take a new node to round 2 with zero payments from `sender` to itself.

    Suggested params carry the node's last round as FirstValid, and a transaction
    whose FirstValid is 0 or 1 has no round to read a block seed from
    (`block BlkSeed` of round FirstValid - 1; round 0 is never readable)."""
    from algosdk.transaction import PaymentTxn, wait_for_confirmation

    while algod.status()["last-round"] < 2:
        pay = PaymentTxn(sender, algod.suggested_params(), sender, 0, note=os.urandom(8))
        wait_for_confirmation(algod, algod.send_transaction(pay.sign(key)), 4)


# An instruction that fails with a message: Puya writes the message on its line (`assert // message`).
_CHECK_LINE = re.compile(r"\s*(?:assert|err)\b[^/]*//\s*(.+?)\s*$")


def assemble_with_checks(algod, teal: str) -> bytes:
    """algod's assembly of `teal`, with the messages of its asserts registered by program counter
    (avm_errors.register_program_checks): a program assembled after template substitution has program counters of
    its own, which its source map gives for each TEAL line."""
    from algosdk.source_map import SourceMap
    from .avm_errors import register_program_checks
    response = algod.compile(teal, source_map=True)
    program = base64.b64decode(response["result"])
    lines, source_map = teal.splitlines(), SourceMap(response["sourcemap"])
    checks = {}
    for line, text in enumerate(lines):
        match = _CHECK_LINE.match(text)
        if match:
            for pc in source_map.get_pcs_for_line(line) or ():
                checks[pc] = match.group(1)
    register_program_checks(program, checks)
    return program


class LocalNet:
    """Lightweight wrapper exposing (client, account) plus the raw algod.

    Also lazy-deploys a tiny "budget helper" app whose only purpose is to
    return immediately; dummy calls to it in a transaction group give the
    real method call extra opcode budget (each app call in the group adds
    700 opcodes, whatever its fee). Exposed as `localnet.budget_helper_id`.
    """

    def __init__(self) -> None:
        self._client = None
        self._account = None
        self._budget_helper_id: int | None = None
        self._assembler: str | None = None
        self._assembled: dict[tuple[str, bytes], bytes] = {}
        self._budget_target_id: int | None = None

    def _connect(self) -> None:
        algod = au.ClientManager.get_algod_client(
            au.ClientManager.get_default_localnet_config(int(os.environ.get("PUYASOL_ALGOD_PORT") or 0) or "algod")
        )
        kmd = au.ClientManager.get_kmd_client(
            au.ClientManager.get_default_localnet_config(int(os.environ.get("PUYASOL_KMD_PORT") or 0) or "kmd")
        )
        # algosdk hardcodes a 30 s per-request timeout. algod needs longer than
        # that to assemble and simulate the largest programs (VANRY is 65 KB of
        # TEAL), and on a loaded machine ordinary requests exceed it too. The
        # failure surfaces as a bare socket TimeoutError deep inside deploy,
        # which reads as a flaky test rather than "this request needed longer" —
        # it cost a full afternoon of chasing phantom regressions.
        _algod_request = algod.algod_request

        def _patient_request(method, requrl, params=None, data=None,
                             headers=None, response_format="json", timeout=300):
            return _algod_request(method, requrl, params, data, headers,
                                  response_format, timeout)

        algod.algod_request = _patient_request

        client = au.AlgorandClient(au.AlgoSdkClients(algod=algod, kmd=kmd))
        # Every transaction the framework builds takes its params from
        # suggested_params() below (a 6-8 GET /params per test otherwise). Every
        # fee field is set explicitly at the call sites, and random notes keep
        # identical cached params from producing duplicate transaction ids.
        client.set_suggested_params_cache_timeout(SUGGESTED_PARAMS_TTL)
        account = client.account.localnet_dispenser()
        client.account.set_signer_from_account(account)
        # Before the client caches any params: none of this session's transactions has FirstValid 0 or 1.
        leave_first_rounds(algod, account.address, account.private_key)
        self._client, self._account = client, account

    @property
    def client(self):
        """The node's client, connected on first use: a test that only compiles never contacts the node."""
        if getattr(self, "_client", None) is None:
            self._connect()
        return self._client

    @client.setter
    def client(self, value) -> None:
        self._client = value

    @property
    def account(self):
        """The funded dispenser account (connects on first use, as `client`)."""
        if getattr(self, "_account", None) is None:
            self._connect()
        return self._account

    @account.setter
    def account(self, value) -> None:
        self._account = value

    @property
    def algod(self):
        return self.client.client.algod

    def suggested_params(self):
        """Suggested params from the client's cache; a fresh deep copy per call,
        so callers may set fee fields on it."""
        return self.client.get_suggested_params()

    def assemble(self, teal: str) -> bytes:
        """algod's assembly of `teal`, cached by the assembler build and the
        exact (fully substituted) source text."""
        if self._assembler is None:
            build = self.algod.versions().get("build") or {}
            self._assembler = repr(sorted(build.items()))
        key = (self._assembler, hashlib.sha256(teal.encode()).digest())
        program = self._assembled.get(key)
        if program is None:
            program = assemble_with_checks(self.algod, teal)
            if len(self._assembled) >= 4096:
                self._assembled.clear()
            self._assembled[key] = program
        return program

    def refresh_suggested_params(self) -> None:
        """Fetch new params now (after a ledger reset the cached rounds are wrong)."""
        self.client.set_suggested_params_cache(self.algod.suggested_params())

    @property
    def budget_target_id(self) -> int:
        """Bare `int 1` app the amplifier inner-calls (also deployed on first use)."""
        _ = self.budget_helper_id
        return self._budget_target_id

    @property
    def budget_helper_id(self) -> int:
        """App id of the shared opcode-budget helper app. Deployed on first use."""
        if self._budget_helper_id is None:
            from algosdk import encoding
            from algosdk.transaction import (
                ApplicationCreateTxn,
                OnComplete,
                StateSchema,
                wait_for_confirmation,
            )

            algod = self.algod

            def _deploy(teal: str) -> int:
                approval = encoding.base64.b64decode(algod.compile(teal)["result"])
                sp0 = self.suggested_params()
                t = ApplicationCreateTxn(
                    sender=self.account.address,
                    sp=sp0,
                    on_complete=OnComplete.NoOpOC,
                    approval_program=approval,
                    clear_program=approval,
                    global_schema=StateSchema(num_uints=0, num_byte_slices=0),
                    local_schema=StateSchema(num_uints=0, num_byte_slices=0),
                    note=os.urandom(8),  # workers share the dispenser and may share cached params
                )
                tid = algod.send_transaction(t.sign(self.account.private_key))
                res = wait_for_confirmation(algod, tid, 4)
                return res["application-index"]

            # OpUp pair: an app cannot inner-call ITSELF (AVM re-entrancy ban),
            # so the amplifier (arg0 btoi = N inner calls, +700 pooled budget
            # each) targets a separate bare `int 1` app. Bare calls to the
            # amplifier (no args) stay cheap no-ops for backward compatibility.
            target_id = _deploy("#pragma version 13\nint 1")
            self._budget_target_id = target_id
            opup_teal = f"""#pragma version 13
txn NumAppArgs
bz done
txna ApplicationArgs 0
btoi
store 0
loop:
load 0
bz done
itxn_begin
int appl
itxn_field TypeEnum
int {target_id}
itxn_field ApplicationID
int 0
itxn_field Fee
itxn_submit
load 0
int 1
-
store 0
b loop
done:
int 1"""
            self._budget_helper_id = _deploy(opup_teal)
        return self._budget_helper_id
