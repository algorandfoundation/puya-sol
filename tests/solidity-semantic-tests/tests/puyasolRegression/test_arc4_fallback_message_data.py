"""Under the ARC-4 profile a call that reaches `fallback` has the application arguments, joined, as its call data:
the fallback's parameter, `msg.data` (also in a function the fallback calls), the assembly call data size and
`msg.sig` all read that value, as Solidity defines them to be one value. A call of three or more arguments gave the
parameter and the assembly call data only the first argument."""
import pytest
from framework import as_int

SOURCE = "puyasolRegression/contracts/arc4_fallback_message_data.sol"


@pytest.mark.parametrize("arguments", [
    ["deadbeef"], ["deadbeef", "0102"], ["deadbeef", "01", "02"], ["deadbeef", "01", "02", "03"], ["aa", "bb", "cc"],
])
def test_fallback_input_is_its_message_data(harness, via_ir, arguments):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir)
    app = harness.deploy(artifacts, "Arc4FallbackMessageData", extra_funding_microalgos=1_000_000)
    first, *rest = (bytes.fromhex(argument) for argument in arguments)
    harness.call_raw(app, first, extra_args=tuple(rest))
    joined = first + b"".join(rest)
    for getter in ("input()", "data()", "inner()"):
        assert bytes(harness.call(app, getter).abi_return) == joined, getter
    assert as_int(harness.call(app, "size()").abi_return) == len(joined)
    assert bytes(harness.call(app, "sig()").abi_return) == (joined + bytes(4))[:4]
