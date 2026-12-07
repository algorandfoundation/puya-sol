"""ast/ lowering: loop narrowing, operand order and memory references. Expectations: solc 0.8.37
on the EVM, legacy and via-IR (they differ only in structCopy)."""
from framework import as_int
from framework.values import evm_selector
from framework.revert import Panic

FIXTURE = "puyasolRegression/contracts/ast_lowering_order.sol"


def plain(value):
    return [plain(item) for item in value] if isinstance(value, (list, tuple)) else value


def test_narrowed_loops(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, "AstLoops", via_yul_behavior=via_ir)
    # The counter's value reaches assembly after the loop.
    assert [as_int(harness.call(app, "whileAsm(uint64)", n).abi_return) for n in (0, 5)] == [0, 5]
    # The second step passes 2^64, where the EVM's loop test fails.
    assert [as_int(harness.call(app, "hugeStep(uint64)", n).abi_return) for n in (2**64 - 1, 2**63, 2**63 - 1)] \
        == [2, 1, 0]


def test_operand_order(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, "AstOperands", via_yul_behavior=via_ir)
    # setSig() rewrites the signature before it is hashed.
    encoded = harness.call(app, "encodeSig()").abi_return
    assert bytes(encoded) == evm_selector("g(uint256)") + (1).to_bytes(32, "big")
    assert as_int(harness.call(app, "structCopy()").abi_return) == (2 if via_ir else 1)


def test_storage_bytes_elements(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, "AstOperands", via_yul_behavior=via_ir)
    assert bytes(harness.call(app, "bytesWrite(uint256,byte)", 1, b"\x05").abi_return) == b"\x01\x15"
    # Panic(0x32) on the EVM; the AVM fails with no payload (docs/src/content/docs/evm/, panic codes).
    assert harness.call(app, "bytesWrite(uint256,byte)", 2, b"\x05", expect_revert=Panic(0x32)).reverted
    assert bytes(harness.call(app, "bytesDelete(uint256)", 0).abi_return) == b"\x00\x15"
    assert harness.call(app, "bytesDelete(uint256)", 2, expect_revert=Panic(0x32)).reverted


def test_tuple_memory_components(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, "AstTuples", via_yul_behavior=via_ir)
    assert plain(harness.call(app, "heldLocal()").abi_return) == [[5], 0, [2]]
    assert plain(harness.call(app, "heldMember()").abi_return) == [[1], [2]]


def test_try_success_reference(harness, via_ir):
    artifacts = harness.compile(FIXTURE, via_yul_behavior=via_ir, extra_args=["--allow-divergence", "try-catch"])
    pair = harness.deploy(artifacts, "AstPair")
    app = harness.deploy(artifacts, "AstTry", fund_wei=1_000_000)
    address = bytes(24) + pair.app_id.to_bytes(8, "big")
    assert as_int(harness.call(app, "aliasResult(address)", address, extra_fee=20_000).abi_return) == 7
