"""The limits of a linked library call (--link-library): an application call carries each argument (one body under
the EVM profile) in at most 4,096 bytes and its results in the callee's log, at most 1,024 bytes with the 4-byte
return prefix. A size known when compiling to be over a limit is a compile error; a result whose size is known only
at run time is checked, with a message, before the library logs it."""
import json
import re

import pytest

from framework.dual import compile_source, dual_call

SOURCE = "puyasolRegression/contracts/linked_library_limits.sol"
LINK = ["--delegatable", "--delegate-calls", "--link-library", "LinkedLimitsLib"]


def test_a_result_over_the_log_limit_is_named(harness):
    artifacts = harness.compile(SOURCE, extra_args=["--contract-abi", "evm", *LINK])
    library = harness.deploy(artifacts, "LinkedLimitsLib", fund_wei=20_000_000)
    app = harness.deploy(artifacts, "LinkedLimits", fund_wei=20_000_000,
                         template_values={"TMPL_LIB_LinkedLimitsLib": library.app_id})
    # 32 + 32 + 928 bytes of encoding fit; 32 + 32 + 1,024 do not.
    assert dual_call(harness, app, "evm", "result(uint256)", (900,), extra_fee=60_000) == (900,)
    with pytest.raises(Exception) as excinfo:
        dual_call(harness, app, "evm", "result(uint256)", (1000,), extra_fee=60_000)
    pc = int(re.search(r"inner tx 0 failed: logic eval error: assert failed pc=(\d+)", str(excinfo.value)).group(1))
    runtime = artifacts.by_contract["LinkedLimitsLib"]["arc56"].with_name("LinkedLimitsLib__runtime.arc56.json")
    messages = {pc: entry.get("errorMessage")
                for entry in json.loads(runtime.read_text())["sourceInfo"]["approval"]["sourceInfo"]
                for pc in entry["pc"]}
    assert "cannot return from a linked library call" in messages[pc]


@pytest.mark.parametrize("profile", ["arc4", "evm"])
@pytest.mark.parametrize(("signature", "message"), [
    ("function big() public pure returns (uint256[40] memory r) {}", "cannot carry results of 1284 bytes: at most 1024"),
    ("function take(uint256[130] memory a) public pure returns (uint256) { return a[0]; }",
     "cannot carry {} of {} bytes: at most 4096"),
], ids=["result", "argument"])
def test_a_size_known_to_be_over_a_limit_is_refused(tmp_path, profile, signature, message):
    call = "L.big()[0]" if "big" in signature else "L.take(a)"
    source = ("library L { " + signature + " }\ncontract C { function f() external returns (uint256) { "
              "uint256[130] memory a; return " + call + "; } }")
    result, _, _ = compile_source(tmp_path, source,
                                  extra=("--contract-abi", profile, "--delegatable", "--delegate-calls", "--link-library", "L"))
    assert result.returncode != 0
    expected = message.format(*(("arguments", 4164) if profile == "evm" else ("an argument", 4160)))
    assert "a linked library call to `L." in result.stdout + result.stderr
    assert expected in result.stdout + result.stderr
