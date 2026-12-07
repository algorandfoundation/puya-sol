"""Program bytecode reuse at deployment, suggested-parameter caching, and the
compile cache's diagnostic sharing, without LocalNet (fake algod)."""

from __future__ import annotations

import base64
import hashlib
import json
import time

import algokit_utils as au
import pytest
from algosdk.transaction import SuggestedParams

from . import deploy as deploy_module
from .compile import place_file
from .localnet import LocalNet, SUGGESTED_PARAMS_TTL, leave_first_rounds


class FakeAlgod:
    """Counts compile() and suggested_params() round trips."""

    def __init__(self):
        self.compiles: list[str] = []
        self.params = 0

    def compile(self, teal: str, source_map: bool = False) -> dict:
        self.compiles.append(teal)
        response = {"result": base64.b64encode(b"asm:" + teal.encode()).decode()}
        if source_map:  # no instruction maps to a line
            response["sourcemap"] = {"version": 3, "sources": [], "names": [], "mappings": ""}
        return response

    def versions(self) -> dict:
        return {"build": {"major": 4, "minor": 0, "build_number": 1, "commit_hash": "abc"}}

    def suggested_params(self, **_kwargs) -> SuggestedParams:
        self.params += 1
        return SuggestedParams(fee=0, first=self.params, last=self.params + 1000, gh="AA==", min_fee=1000)


@pytest.fixture(autouse=True)
def _no_bin_verification(monkeypatch):
    # The fake assembler never matches the fake binaries.
    monkeypatch.delenv("PUYASOL_VERIFY_PROGRAM_BIN", raising=False)


def _localnet(algod: FakeAlgod) -> LocalNet:
    net = object.__new__(LocalNet)
    net.client = au.AlgorandClient(au.AlgoSdkClients(algod=algod))
    net.client.set_suggested_params_cache_timeout(SUGGESTED_PARAMS_TTL)
    net._assembler, net._assembled = None, {}
    return net


def _artifacts(tmp_path, approval: str, clear: str = "#pragma version 10\npushint 1\n", *,
               manifest: bool = True) -> dict:
    files = {"C.approval.teal": approval.encode(), "C.clear.teal": clear.encode(),
             "C.approval.bin": b"bin:" + approval.encode(), "C.clear.bin": b"bin:" + clear.encode()}
    for name, data in files.items():
        (tmp_path / name).write_bytes(data)
    if manifest:
        records = [{"path": name, "sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data)}
                   for name, data in files.items()]
        (tmp_path / "artifact-manifest.json").write_text(json.dumps({"files": records}))
    return {"approval_teal": tmp_path / "C.approval.teal", "clear_teal": tmp_path / "C.clear.teal"}


def test_untemplated_programs_use_the_compiler_binaries(tmp_path):
    algod = FakeAlgod()
    artifacts = _artifacts(tmp_path, "#pragma version 10\npushint 7\n")
    approval, clear = deploy_module.compile_programs(_localnet(algod), artifacts)
    assert approval == b"bin:#pragma version 10\npushint 7\n"
    assert clear == b"bin:#pragma version 10\npushint 1\n"
    assert algod.compiles == []


def test_rewritten_or_unvouched_teal_is_assembled_by_algod(tmp_path):
    algod = FakeAlgod()
    artifacts = _artifacts(tmp_path, "#pragma version 10\npushint 7\n")
    artifacts["approval_teal"].write_text("#pragma version 10\npushint 8\n")  # a test rewrote it
    approval, _ = deploy_module.compile_programs(_localnet(algod), artifacts)
    assert approval == b"asm:#pragma version 10\npushint 8\n"
    assert algod.compiles == ["#pragma version 10\npushint 8\n"]

    other = tmp_path / "unvouched"
    other.mkdir()
    algod = FakeAlgod()
    deploy_module.compile_programs(_localnet(algod), _artifacts(other, "#pragma version 10\n", manifest=False))
    assert len(algod.compiles) == 2


def test_templated_programs_are_assembled_once_per_substituted_text(tmp_path):
    algod = FakeAlgod()
    net = _localnet(algod)
    teal = "#pragma version 10\npushbytes TMPL_CHILD\npushint TMPL_ID\n"
    artifacts = _artifacts(tmp_path, teal)
    values = {"TMPL_CHILD": "abcd", "TMPL_ID": 5}
    first = deploy_module.compile_programs(net, artifacts, values)
    again = deploy_module.compile_programs(net, artifacts, values)
    other = deploy_module.compile_programs(net, artifacts, {**values, "TMPL_ID": 6})
    assert first == again != other
    assert first[0] == b"asm:#pragma version 10\npushbytes 0xabcd\npushint 5\n"
    # Approval twice (two substitutions); the untemplated clear program never.
    assert algod.compiles == ["#pragma version 10\npushbytes 0xabcd\npushint 5\n",
                              "#pragma version 10\npushbytes 0xabcd\npushint 6\n"]


def test_unsubstituted_placeholder_is_never_taken_from_the_binary(tmp_path):
    algod = FakeAlgod()
    teal = "#pragma version 10\npushint TMPL_MISSING\n"
    approval, _ = deploy_module.compile_programs(_localnet(algod), _artifacts(tmp_path, teal))
    assert approval == b"asm:" + teal.encode()


def test_suggested_params_are_cached_in_seconds_and_copied(monkeypatch):
    algod = FakeAlgod()
    net = _localnet(algod)
    now = [1000.0]
    monkeypatch.setattr(time, "time", lambda: now[0])
    first = net.suggested_params()
    first.fee = 12345
    second = net.suggested_params()
    assert algod.params == 1 and second.fee == 0  # one round trip; each caller gets its own copy
    now[0] += SUGGESTED_PARAMS_TTL - 0.5  # the timeout is seconds, not milliseconds
    net.suggested_params()
    assert algod.params == 1
    now[0] += 1
    assert net.suggested_params().first == 2 and algod.params == 2
    net.refresh_suggested_params()
    assert net.suggested_params().first == 3


class FakeChain:
    """A dev-mode node as far as rounds go: every transaction sent makes one."""

    def __init__(self, last_round: int):
        self.last_round = last_round
        self.first_valids: list[int] = []

    def status(self) -> dict:
        return {"last-round": self.last_round}

    def suggested_params(self) -> SuggestedParams:
        return SuggestedParams(fee=0, first=self.last_round, last=self.last_round + 1000, gh="AA==",
                               flat_fee=True, min_fee=1000)

    def send_transaction(self, signed) -> str:
        self.first_valids.append(signed.transaction.first_valid_round)
        self.last_round += 1
        return signed.get_txid()

    def pending_transaction_info(self, _txid: str) -> dict:
        return {"confirmed-round": self.last_round}


@pytest.mark.parametrize("last_round, sent", [(0, [0, 1]), (1, [1]), (2, []), (500, [])])
def test_a_new_node_is_taken_to_round_two(last_round, sent):
    from algosdk import account

    key, address = account.generate_account()
    chain = FakeChain(last_round)
    leave_first_rounds(chain, address, key)
    assert chain.first_valids == sent and chain.last_round == max(last_round, 2)
    assert chain.suggested_params().first >= 2


def test_diagnostics_are_linked_and_artifacts_copied(tmp_path):
    cache, out = tmp_path / "cache", tmp_path / "out"
    cache.mkdir()
    (cache / "puya-sol.log").write_text("log")
    (cache / "C.approval.teal").write_text("teal")
    for name in ("puya-sol.log", "C.approval.teal"):
        place_file(cache / name, out / name)
    assert (out / "puya-sol.log").stat().st_ino == (cache / "puya-sol.log").stat().st_ino
    assert (out / "C.approval.teal").stat().st_ino != (cache / "C.approval.teal").stat().st_ino
    # Replacing a placed file never writes through the link into the cache.
    (tmp_path / "new").mkdir()
    (tmp_path / "new" / "puya-sol.log").write_text("other log")
    place_file(tmp_path / "new" / "puya-sol.log", out / "puya-sol.log")
    assert (cache / "puya-sol.log").read_text() == "log"


def test_a_compile_breaks_links_to_cached_diagnostics(tmp_path):
    from .compile import _unlink_diagnostics
    cache, out = tmp_path / "cache", tmp_path / "out"
    cache.mkdir()
    (cache / "puya-sol.log").write_text("log")
    place_file(cache / "puya-sol.log", out / "nested" / "puya-sol.log")
    _unlink_diagnostics(out)
    assert not (out / "nested" / "puya-sol.log").exists() and (cache / "puya-sol.log").read_text() == "log"
