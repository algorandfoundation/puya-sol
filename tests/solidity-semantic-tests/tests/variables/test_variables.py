"""Tests for the variables category."""

from framework import as_int, as_bytes, as_signed_int


def test_transient_int128_signextend(harness):
    """variables/contracts/transient_int128_signext_check.sol

    CUSTOM regression guard (NOT vendored from the upstream Solidity semantic
    suite). A signed sub-256 transient variable (int128) is stored as its raw
    N-bit two's complement and must be sign-extended to canonical 256-bit on
    read, so it compares/arithmetics equal to a scalar of the same value
    (before the fix a read of -5 yielded 2^128-5).
    """
    app = harness.compile_and_deploy("variables/contracts/transient_int128_signext_check.sol")
    # write-then-read round-trip within one call, compared to the scalar
    assert harness.call(app, "roundtrip(int128)", -5).abi_return is True
    assert harness.call(app, "roundtrip(int128)", 777).abi_return is True
    assert harness.call(app, "roundtrip(int128)", -(2 ** 126)).abi_return is True
    # the read sign-extends, so widening to int256 preserves the sign
    assert as_signed_int(harness.call(app, "widen(int128)", -5).abi_return) == -5
    assert as_signed_int(harness.call(app, "widen(int128)", -(2 ** 126)).abi_return) == -(2 ** 126)


def test_delete_local(harness):
    app = harness.compile_and_deploy("variables/contracts/delete_local.sol")
    # delLocal() -> 0
    assert as_int(harness.call(app, "delLocal()").abi_return) == 0

def test_delete_locals(harness):
    app = harness.compile_and_deploy("variables/contracts/delete_locals.sol")
    # delLocal() -> 6, 7
    r = harness.call(app, "delLocal()")
    assert tuple(as_int(x) for x in r.abi_return) == (6, 7)

def test_delete_transient_state_variable(harness):
    app = harness.compile_and_deploy("variables/contracts/delete_transient_state_variable.sol")
    # f() -> 0
    assert as_int(harness.call(app, "f()").abi_return) == 0

def test_delete_transient_state_variable_non_zero_offset(harness):
    app = harness.compile_and_deploy('variables/contracts/delete_transient_state_variable_non_zero_offset.sol')
    r = harness.call(app, 'f()')
    # ARC-4 bytes14 is byte[14] (raw bytes), not solc's left-aligned 32-byte word;
    # the delete-y-at-nonzero-offset packed-slot semantics are what's under test.
    assert as_bytes(r.abi_return[0]) == bytes.fromhex('ff' * 14)
    assert as_int(r.abi_return[1]) == 0
    assert as_int(r.abi_return[2]) == 0xffffffffffffffffffffffffffff

def test_mapping_local_assignment(harness):
    app = harness.compile_and_deploy("variables/contracts/mapping_local_assignment.sol")
    # f() -> 42, 0, 0, 21
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (42, 0, 0, 21)

def test_mapping_local_compound_assignment(harness):
    app = harness.compile_and_deploy("variables/contracts/mapping_local_compound_assignment.sol")
    # f() -> 42, 0, 0, 21
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (42, 0, 0, 21)

def test_mapping_local_tuple_assignment(harness):
    app = harness.compile_and_deploy("variables/contracts/mapping_local_tuple_assignment.sol")
    # f() -> 42, 0, 0, 21
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (42, 0, 0, 21)

def test_public_state_overridding(harness):
    app = harness.compile_and_deploy("variables/contracts/public_state_overridding.sol")
    # test() -> 0
    assert as_int(harness.call(app, "test()").abi_return) == 0
    # set() ->
    harness.call(app, "set()")
    # (void return — call succeeding is the assertion)
    # test() -> 2
    assert as_int(harness.call(app, "test()").abi_return) == 2

def test_public_state_overridding_dynamic_struct(harness):
    app = harness.compile_and_deploy("variables/contracts/public_state_overridding_dynamic_struct.sol")
    # test() returns (v, s) — the auto-generated struct getter.
    r = harness.call(app, "test()")
    assert as_int(r.abi_return[0]) == 0
    assert r.abi_return[1] == ""
    harness.call(app, "set()")
    r = harness.call(app, "test()")
    assert as_int(r.abi_return[0]) == 2
    assert r.abi_return[1] == "statevar"

def test_public_state_overridding_mapping_to_dynamic_struct(harness):
    app = harness.compile_and_deploy("variables/contracts/public_state_overridding_mapping_to_dynamic_struct.sol")
    # test(uint256) returns (v, s) — mapping(uint256 => S) auto-getter.
    r = harness.call(app, "test(uint256)", 0)
    assert as_int(r.abi_return[0]) == 0
    assert r.abi_return[1] == ""
    r = harness.call(app, "test(uint256)", 42)
    assert as_int(r.abi_return[0]) == 0
    assert r.abi_return[1] == ""
    harness.call(app, "set()")
    r = harness.call(app, "test(uint256)", 0)
    assert as_int(r.abi_return[0]) == 0
    assert r.abi_return[1] == ""
    r = harness.call(app, "test(uint256)", 42)
    assert as_int(r.abi_return[0]) == 2
    assert r.abi_return[1] == "statevar"

def test_storing_invalid_boolean(harness):
    app = harness.compile_and_deploy("variables/contracts/storing_invalid_boolean.sol")
    # set() -> 1
    assert as_int(harness.call(app, "set()").abi_return) == 1
    # perm() -> true
    r = harness.call(app, "perm()")
    assert bool(as_int(r.abi_return)) is True
    # ret() -> true
    r = harness.call(app, "ret()")
    assert bool(as_int(r.abi_return)) is True
    # ev() -> 1
    assert as_int(harness.call(app, "ev()").abi_return) == 1

def test_transient_function_type_state_variable(harness):
    app = harness.compile_and_deploy("variables/contracts/transient_function_type_state_variable.sol")
    # test() -> true
    r = harness.call(app, "test()")
    assert bool(as_int(r.abi_return)) is True

def test_transient_state_address_variable_members(harness):
    app = harness.compile_and_deploy('variables/contracts/transient_state_address_variable_members.sol')

def test_transient_state_enum_variable(harness):
    app = harness.compile_and_deploy("variables/contracts/transient_state_enum_variable.sol")
    # f() ->
    harness.call(app, "f()")
    # (void return — call succeeding is the assertion)

def test_transient_state_variable(harness):
    app = harness.compile_and_deploy("variables/contracts/transient_state_variable.sol")
    # x() -> 0
    assert as_int(harness.call(app, "x()").abi_return) == 0
    # g() -> 8
    assert as_int(harness.call(app, "g()").abi_return) == 8
    # h() -> 0
    assert as_int(harness.call(app, "h()").abi_return) == 0

def test_transient_state_variable_cleanup_assignment(harness):
    app = harness.compile_and_deploy("variables/contracts/transient_state_variable_cleanup_assignment.sol")
    # f() -> 0xff
    assert as_int(harness.call(app, "f()").abi_return) == 255

def test_transient_state_variable_cleanup_tstore(harness):
    app = harness.compile_and_deploy("variables/contracts/transient_state_variable_cleanup_tstore.sol")
    # f() -> 0xff
    assert as_int(harness.call(app, "f()").abi_return) == 255

def test_transient_state_variable_slot_inline_assembly(harness):
    from framework.evm import EVM, evm_call
    # EVM profile: `a` packs beside `w` (no algorand-address form).
    app = harness.compile_and_deploy("variables/contracts/transient_state_variable_slot_inline_assembly.sol",
                                     extra_args=EVM)
    assert evm_call(harness, app, "f()", returns=["uint256"] * 2) == (0, 0)
    assert evm_call(harness, app, "g()", returns=["uint256"] * 2) == (1, 0)
    assert evm_call(harness, app, "h()", returns=["uint256"] * 2) == (1, 1)  # canonical solc layout

def test_transient_state_variable_slots_and_offsets(harness):
    app = harness.compile_and_deploy("variables/contracts/transient_state_variable_slots_and_offsets.sol")
    # f() -> 1, 2, 3, 4
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (1, 2, 3, 4)

def test_transient_state_variable_tuple_assignment(harness):
    app = harness.compile_and_deploy("variables/contracts/transient_state_variable_tuple_assignment.sol")
    # f() -> 2, 3, 4
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (2, 3, 4)

def test_transient_state_variable_udvt(harness):
    app = harness.compile_and_deploy("variables/contracts/transient_state_variable_udvt.sol")
    # x() -> 0
    assert as_int(harness.call(app, "x()").abi_return) == 0
    # g() -> 2
    assert as_int(harness.call(app, "g()").abi_return) == 2
    # h() -> 0
    assert as_int(harness.call(app, "h()").abi_return) == 0


def test_tuple_destructure_shadow(harness):
    """variables/contracts/tuple_destructure_shadow.sol

    CUSTOM regression guard (NOT vendored). A tuple-destructured local that
    shadows an outer variable must get a shadow-safe unique name; before the fix
    the inner destructured `a` overwrote the outer `a` (shadowTuple returned 1,
    not 100). The single-decl path was already correct.
    """
    app = harness.compile_and_deploy("variables/contracts/tuple_destructure_shadow.sol")
    assert as_int(harness.call(app, "shadowTuple()").abi_return) == 100
    assert as_int(harness.call(app, "shadowSingle()").abi_return) == 100
