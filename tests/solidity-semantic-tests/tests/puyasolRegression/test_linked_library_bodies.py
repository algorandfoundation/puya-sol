"""A call to a public function of a library linked with --link-library runs in the library's own program: the caller
holds no copy of that function, nor of what only it calls. An internal library function runs in the caller, as solc
compiles it, and so does a public function it calls by name. A call at creation (an immutable's initializer) is a
call to the library's program too. Results are solc 0.8.38's on py-evm with the library deployed and linked, the
same under both of its code generators."""
import re
from pathlib import Path

import pytest

from framework.dual import compile_source, dual_call

CONTRACTS = Path(__file__).parent / "contracts"
LINKED = ("--delegatable", "--delegate-calls", "--link-library", "Rates")
CALLS = (  # signature, arguments, result (None: reverts with an index panic)
    ("atCreation()", (), 105),
    ("quote(uint256)", (0,), 0),
    ("quote(uint256)", (100,), 105),
    ("quote(uint256)", (7,), 7),
    ("scaled(uint256)", (0,), 1),
    ("scaled(uint256)", (7,), 15),
    ("withFee(uint256)", (0,), 0),
    ("withFee(uint256)", (100,), 101),
    ("withFee(uint256)", (12345,), 12468),
    ("store(uint256)", (11,), 1),
    ("store(uint256)", (22,), 2),
    ("at(uint256)", (0,), 11),
    ("at(uint256)", (1,), 22),
    ("at(uint256)", (2,), None),
)


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_calls_into_a_linked_library(harness, via_ir, profile):
    artifacts = harness.compile("puyasolRegression/contracts/linked_library_bodies.sol", via_yul_behavior=via_ir,
                                extra_args=["--contract-abi", profile, *LINKED])
    library = harness.deploy(artifacts, "Rates", fund_wei=20_000_000)
    quoter = harness.deploy(artifacts, "Quoter", fund_wei=20_000_000,
                            template_values={"TMPL_LIB_Rates": library.app_id})
    wrong = []
    for signature, arguments, expected in CALLS:
        got = dual_call(harness, quoter, profile, signature, arguments, reverts=expected is None, extra_fee=60_000)
        if got != (None if expected is None else (expected,)):
            wrong.append((signature, arguments, got, expected))
    assert not wrong


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_the_caller_holds_only_the_library_functions_it_runs(tmp_path, profile):
    source = (CONTRACTS / "linked_library_bodies.sol").read_text()
    result, roots, _ = compile_source(tmp_path, source, extra=("--contract-abi", profile, *LINKED))
    assert result.returncode == 0, result.stderr[-2000:]
    programs = [root for root in roots if root.get("_type") == "Contract" and root["name"].split("__")[0] == "Quoter"]
    assert programs
    for program in programs:
        held = {match.group(1) for method in program["methods"]
                if (match := re.fullmatch(r"__hostfn_Rates_(\w+?)_\d+", method["member_name"]))}
        assert held == {"withFee", "bonus"}, (program["name"], held)
