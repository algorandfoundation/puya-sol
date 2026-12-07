"""A program that runs as a delegate copy runs inside an inner application call, so the transaction, the group and
the group's scratch that AVM.sol reads there are the inner call's, not the caller's. Each such read compiles with a
warning that says so; without delegate copies there is no warning."""
import pytest

from framework.dual import compile_source

SOURCE = """import "libs/AVM.sol";
contract C {
    function reads() external view returns (bytes memory note, uint64 size, bytes32 group, bytes memory arg,
                                             uint64 scratch, address first) {
        note = Txn.note();
        size = Group.size();
        group = Global.groupId();
        arg = Txn.appArg(0);
        scratch = Scratch.load(0, 11);
        first = Group.txnSender(0);
    }
}
"""
READS = ("Txn.note", "Group.size", "Global.groupId", "Txn.appArg", "Scratch.load", "Group.txnSender")
WARNING = "in a program that runs as a delegate copy reads the inner call that runs the copy"


@pytest.mark.parametrize("delegatable", [False, True])
def test_reads_of_the_inner_call_warn_in_a_delegate_copy(tmp_path, delegatable):
    result, roots, _ = compile_source(tmp_path, SOURCE, extra=("--delegatable", "--delegate-calls",) if delegatable else ())
    output = result.stdout + result.stderr
    assert result.returncode == 0 and roots, output
    warned = [read for read in READS if f"{read}() {WARNING}" in output]
    assert warned == (list(READS) if delegatable else []), output
