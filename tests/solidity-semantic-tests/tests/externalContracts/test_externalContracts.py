"""Tests for the externalContracts category."""
from framework import as_int, as_bytes
from framework.evm import EVM, replay_expectation_lines


def test_FixedFeeRegistrar(harness):
    """The enormous sparse Record array lives in hashed slot boxes; absent reads create none."""
    app = harness.compile_and_deploy('externalContracts/contracts/FixedFeeRegistrar.sol')
    boxes = harness.localnet.algod.application_boxes(app.app_id)
    for name in ('absent', 'another absent record'):
        assert as_bytes(harness.call(app, 'content(string)', name).abi_return) == bytes(32)
    assert harness.localnet.algod.application_boxes(app.app_id) == boxes

def test_base64(harness):
    """externalContracts/contracts/base64.sol

    encode_no_asm (plain-Solidity Base64) is exercised across the full
    RFC4648 vector set. encode_inline_asm walks raw EVM memory pointers
    (mload/mstore8) in Yul; only its empty-input case is checked here —
    non-empty inputs need EVM-memory-model fidelity beyond puya-sol's
    blob-backed memory model.
    """
    app = harness.compile_and_deploy('externalContracts/contracts/base64.sol')
    # encode_no_asm — RFC4648 §10 vectors.
    for src, want in [
        (b"", ""), (b"f", "Zg=="), (b"fo", "Zm8="), (b"foo", "Zm9v"),
        (b"foob", "Zm9vYg=="), (b"fooba", "Zm9vYmE="), (b"foobar", "Zm9vYmFy"),
    ]:
        r = harness.call(app, 'encode_no_asm(bytes)', src)
        assert r.abi_return == want
    # encode_inline_asm — empty input only (see docstring).
    r = harness.call(app, 'encode_inline_asm(bytes)', b"")
    assert r.abi_return == ""

def test_deposit_contract(harness):
    """externalContracts/contracts/deposit_contract.sol — ETH 2.0 deposit contract."""
    # The constructor precomputes a 32-level zero-hash merkle branch (opcode-heavy); pool deploy budget.
    app = harness.compile_and_deploy('externalContracts/contracts/deposit_contract.sol',
                                     postinit_budget_pool=14)
    # The lines before the first deposit. The two interface ids that solc answers true are xors of EVM selectors:
    # an ARC-4 program has ARC-4 selectors, so those two lines run under the EVM ABI below.
    assert harness.call(app, "supportsInterface(bytes4)", bytes(4), extra_fee=100_000).abi_return is False
    assert harness.call(app, "supportsInterface(bytes4)", b"\xff" * 4, extra_fee=100_000).abi_return is False
    assert as_bytes(harness.call(app, "get_deposit_root()", extra_fee=100_000).abi_return) == bytes.fromhex(
        "d70a234731285c6804c2a4f56711ddb8c82c99740f207854891028af34e27e5e")
    assert as_bytes(harness.call(app, "get_deposit_count()", extra_fee=100_000).abi_return) == bytes(8)
    # The expectation lines before the first deposit, with solc's calldata, under the EVM ABI. The deposits are
    # not made: they carry 1 and 32 ether, and a payment is counted in microalgos, of which the test account
    # holds far less than 10^18 (32 * 10^18 does not fit the amount field). The lines after them read the
    # state the deposits leave.
    evm = harness.compile_and_deploy(
        "externalContracts/contracts/deposit_contract.sol", extra_args=EVM, postinit_budget_pool=14)
    replay_expectation_lines(harness, evm, [
        ("supportsInterface(bytes4)", (0x0,), (0,)),
        ("supportsInterface(bytes4)", (0xffffffff00000000000000000000000000000000000000000000000000000000,), (0,)),
        ("supportsInterface(bytes4)", (0x01ffc9a700000000000000000000000000000000000000000000000000000000,), (1,)),
        ("supportsInterface(bytes4)", (0x8564090700000000000000000000000000000000000000000000000000000000,), (1,)),
        ("get_deposit_root()", (), (0xd70a234731285c6804c2a4f56711ddb8c82c99740f207854891028af34e27e5e,)),
        ("get_deposit_count()", (), (0x20, 8, 0)),
        ("get_deposit_root()", (), (0xd70a234731285c6804c2a4f56711ddb8c82c99740f207854891028af34e27e5e,)),
        ("get_deposit_count()", (), (0x20, 8, 0)),
    ], extra_fee=100_000, budget_pool=12)

def test_prbmath_signed(harness):
    app = harness.compile_and_deploy('externalContracts/contracts/prbmath_signed.sol')
    r = harness.call(app, 'div(int256,int256)', 3141592653589793238, 88714123)
    assert as_int(r.abi_return) == 35412542528203691288251815328
    assert as_int(harness.call(app, 'exp(int256)', 3141592653589793238).abi_return) == 23140692632779268978
    assert as_int(harness.call(app, 'exp2(int256)', 3141592653589793238).abi_return) == 8824977827076287620
    assert as_int(harness.call(app, 'gm(int256,int256)', 3141592653589793238, 88714123).abi_return) == 16694419339601
    assert as_int(harness.call(app, 'log10(int256)', 3141592653589793238).abi_return) == 4971498726941338506
    assert as_int(harness.call(app, 'log2(int256)', 3141592653589793238).abi_return) == 1651496129472318782
    assert as_int(harness.call(app, 'mul(int256,int256)', 3141592653589793238, 88714123).abi_return) == 278703637
    assert as_int(harness.call(app, 'pow(int256,uint256)', 3141592653589793238, 5).abi_return) == 306019684785281453040
    assert as_int(harness.call(app, 'sqrt(int256)', 3141592653589793238).abi_return) == 1772453850905516027
    r = harness.call(app, 'benchmark(int256)', 3141592653589793238)
    assert tuple(as_int(x) for x in r.abi_return) == (998882724338592125, 1000000000000000000, 1000000000000000000,)

def test_prbmath_unsigned(harness):
    app = harness.compile_and_deploy('externalContracts/contracts/prbmath_unsigned.sol')
    r = harness.call(app, 'div(uint256,uint256)', 3141592653589793238, 88714123)
    assert as_int(r.abi_return) == 35412542528203691288251815328
    assert as_int(harness.call(app, 'exp(uint256)', 3141592653589793238).abi_return) == 23140692632779268978
    assert as_int(harness.call(app, 'exp2(uint256)', 3141592653589793238).abi_return) == 8824977827076287620
    assert as_int(harness.call(app, 'gm(uint256,uint256)', 3141592653589793238, 88714123).abi_return) == 16694419339601
    assert as_int(harness.call(app, 'log10(uint256)', 3141592653589793238).abi_return) == 0x44fe4fc084a52b8a
    assert as_int(harness.call(app, 'log2(uint256)', 3141592653589793238).abi_return) == 1651496129472318782
    assert as_int(harness.call(app, 'mul(uint256,uint256)', 3141592653589793238, 88714123).abi_return) == 278703637
    assert as_int(harness.call(app, 'pow(uint256,uint256)', 3141592653589793238, 5).abi_return) == 306019684785281453040
    assert as_int(harness.call(app, 'sqrt(uint256)', 3141592653589793238).abi_return) == 1772453850905516027
    r = harness.call(app, 'benchmark(uint256)', 3141592653589793238)
    assert tuple(as_int(x) for x in r.abi_return) == (998882724338592125, 1000000000000000000, 1000000000000000000,)

def test_ramanujan_pi(harness):
    app = harness.compile_and_deploy("externalContracts/contracts/ramanujan_pi.sol")
    # prb_pi() -> 3141592656369545286
    assert as_int(harness.call(app, "prb_pi()").abi_return) == 3141592656369545286

def test_snark(harness):
    app = harness.compile_and_deploy('externalContracts/contracts/snark.sol')
    for call in ("f()", "g()", "pair()"):
        assert harness.call(app, call, extra_fee=100_000).abi_return is True, call
    # verifyTx() -> true is not called: it allocates more than the five memory pages a program has by default, and
    # with `--evm-memory-slots 12` its pairing checks need more opcodes than a group of 16 pools (both measured).

def test_strings(harness):
    app = harness.compile_and_deploy('externalContracts/contracts/strings.sol')
    hello = "hello world"
    # toSlice returns the slice's length and its memory pointer.
    assert [as_int(v) for v in harness.call(app, "toSlice(string)", hello, extra_fee=400_000).abi_return] == [11, 0xa0]
    assert harness.call(app, "roundtrip(string)", hello, extra_fee=400_000).abi_return == hello
    assert as_int(harness.call(app, "utf8len(string)", "\U0001F603" * 4, extra_fee=400_000).abi_return) == 4
    # multiconcat joins the string with itself three times over: eight copies.
    assert harness.call(app, "multiconcat(string,uint256)", hello, 3, extra_fee=400_000).abi_return == hello * 8
    # benchmark(string,bytes32) -> 0x2020 is not called: it allocates more than the five memory pages a program has
    # by default (measured: the capacity check at 20,480 bytes fails).
