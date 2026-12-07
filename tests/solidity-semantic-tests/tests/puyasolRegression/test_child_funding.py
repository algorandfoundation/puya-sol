"""A contract created with `new` is funded from its creator's escrow: an account's minimum balance, the deposits of
its declared storage, for each `new` site of its code the deposit and the funding of what it creates, and an
allowance for what it does after its construction; every `new` says so in a warning, and a site one call can run more
than once is named as not counted (Costs the escrow pays). Expected value: run(5) = 6 from solc 0.8.38 (1835d247) on
py-evm, legacy and via-IR. The amounts are the AVM's own: the EVM has none."""
import json
import os
import subprocess
from pathlib import Path

from framework import as_int
from framework.paths import COMPILER, PUYA

FIXTURE = "puyasolRegression/contracts/child_funding.sol"
SOURCE = Path(__file__).parent / "contracts" / "child_funding.sol"
MIN_BALANCE = 100_000
ALLOWANCE = 4_000_000
# A declared page box of one word: 2,500 + 400 for each byte of its 32-byte name and of its one word.
ONE_WORD_PAGE = 2_500 + 400 * (32 + 32)


def creation_deposit(out: Path, name: str) -> int:
    """What creating `name` adds to its creator's minimum balance: the application, its extra pages, its schema."""
    schema = json.loads((out / f"{name}.arc56.json").read_text())["state"]["schema"]["global"]
    size = (out / f"{name}.approval.bin").stat().st_size + (out / f"{name}.clear.bin").stat().st_size
    return 100_000 * (1 + (size - 1) // 2048) + 28_500 * schema["ints"] + 50_000 * schema["bytes"]


def test_a_child_creates_a_contract_after_its_construction(harness):
    app = harness.deploy(harness.compile(FIXTURE), "Top")
    assert as_int(harness.call(app, "run(uint256)", 5, extra_fee=20_000).abi_return) == 6


def test_a_child_is_funded_for_what_it_creates(harness):
    compiled = harness.compile(FIXTURE)
    out = Path(compiled.by_contract["Top"]["approval_teal"]).parent
    app = harness.deploy(compiled, "Top")
    leaf = MIN_BALANCE + ONE_WORD_PAGE + ALLOWANCE
    middle = MIN_BALANCE + ONE_WORD_PAGE + ALLOWANCE + creation_deposit(out, "Leaf") + leaf
    assert as_int(harness.call(app, "middleBalance()", extra_fee=20_000).abi_return) == middle


def test_every_new_warns_and_names_what_it_does_not_count(tmp_path):
    result = subprocess.run([str(COMPILER), "--source", str(SOURCE), "--output-dir", str(tmp_path),
                             "--puya-path", str(PUYA), "--no-puya", "--allow-divergence", "address-balance-units"],
                            text=True, capture_output=True, timeout=180,
                            env={k: v for k, v in os.environ.items() if k != "PYTHONPATH"})
    output = result.stdout + result.stderr
    assert result.returncode == 0, output
    lines = [line for line in output.splitlines() if "funds" in line and "account from this contract's" in line]
    middle = [line for line in lines if "`new Middle` funds Middle's account" in line]
    assert len(middle) == 2, output
    assert all(f"{ONE_WORD_PAGE} for the boxes of its declared variables" in line
               and "the deposits and funding of the contracts it creates" in line
               and f"{ALLOWANCE} for what it stores, copies or calls after its construction" in line
               for line in middle), middle
    looper = [line for line in lines if "`new Looper` funds Looper's account" in line]
    assert len(looper) == 1 and ("Not counted, as one call can run them more than once: Looper creates Leaf in a "
                                 "loop or a recursion.") in looper[0], looper
    assert "the deposits and funding of the contracts it creates" not in looper[0], looper
    leaf = [line for line in lines if "`new Leaf` funds Leaf's account" in line]
    assert len(leaf) == 2 and not any("Not counted" in line for line in leaf), leaf
