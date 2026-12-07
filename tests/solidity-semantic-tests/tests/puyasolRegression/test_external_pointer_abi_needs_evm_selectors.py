"""An external function pointer in EVM ABI form is address ++ solc's selector; in the ARC-4 profile the pointer calls
through its ARC-4 route selector, which only --evm-selectors keeps beside solc's. Without it both directions are
compile errors: an encoded word would carry the route selector as solc's, a decoded pointer solc's as its route."""
import pytest

from framework.dual import compile_source

SOURCE = """contract C {
    struct P { function() external f; }
    function f() external {}
    function out() external view returns (bytes memory) { return abi.encode(this.f); }
    function into(bytes calldata data) external pure returns (address) {
        P memory p = abi.decode(data, (P));
        return p.f.address;
    }
}
"""


@pytest.mark.parametrize("evm_selectors", [False, True])
def test_external_pointer_in_abi_form_needs_evm_selectors(tmp_path, evm_selectors):
    result, roots, _ = compile_source(tmp_path, SOURCE, extra=("--evm-selectors",) if evm_selectors else ())
    output = result.stdout + result.stderr
    refusal = "canonical ABI {} of an opaque external-function pointer requires --evm-selectors"
    refusals = [direction for direction in ("encoding", "decoding") if refusal.format(direction) in output]
    if evm_selectors:
        assert result.returncode == 0 and roots and not refusals, output
    else:
        assert result.returncode != 0 and refusals == ["encoding", "decoding"], output
