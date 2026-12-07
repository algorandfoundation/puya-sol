"""A function without results answers with an empty return record. A caller takes the last log of a call as its
return data when the log starts with the record's prefix 0x151f7c75, and the last log of a function without results
can start with it: an anonymous event whose first value is an argument, or a Yul log, also in a function whose
assembly `return` is on another path. Values from solc 0.8.39 on py-evm, the same under both code generators: every
call returns no data, so SafeERC20's rule accepts it."""
import pytest
from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/void_route_record.sol"
PREFIX = bytes.fromhex("151f7c75")
CALLS = [
    ("tagged(bytes4)", (bytes.fromhex("11223344"),)),
    ("tagged(bytes4)", (PREFIX,)),
    ("marked(uint256)", (5,)),
    ("marked(uint256)", (int.from_bytes(PREFIX + bytes(28), "big"),)),
    ("named(bytes4)", (PREFIX,)),
    ("logged(bytes32)", (PREFIX + bytes(28),)),
]


@pytest.mark.parametrize("events", ["arc28", "evm"])
def test_the_last_log_of_a_function_without_results_is_not_return_data(harness, via_ir, events):
    extra = ["--contract-abi", "evm"] + (["--events", "evm"] if events == "evm" else [])
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=extra)
    app = harness.deploy(artifacts, "VoidRouteRecord", fund_wei=10_000_000, postinit_inner_txns=4)
    for signature, arguments in CALLS:
        assert dual_call(harness, app, "evm", signature, arguments, ("uint256", "bool")) == (0, True), signature
    assert dual_call(harness, app, "evm", "typed(bytes4)", (PREFIX,)) == (0,)


EARLY = [(PREFIX + bytes(28), False), (PREFIX + bytes(28), True), (bytes(32), False)]


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_a_function_whose_assembly_return_is_on_another_path_answers_with_the_empty_record(harness, via_ir, profile):
    """An ARC-4 caller reaches the function through its EVM-calldata route."""
    extra = ["--evm-calldata-routes"] if profile == "arc4" else ["--contract-abi", "evm"]
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=extra)
    app = harness.deploy(artifacts, "VoidRouteRecord", fund_wei=10_000_000, postinit_inner_txns=4)
    for word, stop in EARLY:
        assert dual_call(harness, app, profile, "early(bytes32,bool)", (word, stop), ("uint256", "bool")) == (0, True), \
            (word.hex(), stop)
