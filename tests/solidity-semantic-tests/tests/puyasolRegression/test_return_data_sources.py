"""What replaces the return data where solc emits a call. An unlinked public library function runs in a DELEGATECALL
frame that returns the encoding of its results, nothing when it has none, whatever the calls inside it left. sha256,
ripemd160 and ecrecover are STATICCALLs to precompiles 2, 3 and 1: their 32-byte output is the return data, and an
ecrecover the precompile refuses leaves none. Values from solc 0.8.38 on py-evm, the same under both of its code
generators (py-evm's RIPEMD-160 precompile computed with pycryptodome's hash, which its OpenSSL build lacks)."""
from framework.dual import compile_app, dual_call

SHA256_ABC = bytes.fromhex("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")
RIPEMD160_ABC = bytes.fromhex("8eb208f7e05d987a9b044a8e98c6b087f15a0bfc")
RIPEMD160_EMPTY = bytes.fromhex("9c1185a5c5e9fc54612808977ee8f548b2258d31")
# keccak256("return data") signed with the private key 0x11 * 32 (v = 27), and the signer's address.
HASH = bytes.fromhex("d40b437fa5a0491261f1bf4e00d14740f079f9145b7fb8031d95262032e4820d")
R = bytes.fromhex("c94f520a01ecdaef786b6ad4ec7ec030c9051efdc4e1a767d7e4e8791812f7ee")
S = bytes.fromhex("14f637e9c917155c0d58587ecf315de11d7507324fc20521a0e615719f2e7241")
SIGNER = bytes.fromhex("19e7e376e7c213b7e7e7e46cc70a5dd086daff2a")


def word(value):
    return value.rjust(32, b"\0")


def test_return_data_after_library_calls_and_precompile_builtins(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "return_data_sources", via_ir, profile), "ReturnDataSources")
    assert dual_call(harness, app, profile, "afterVoidLibrary()") == (0,)
    assert dual_call(harness, app, profile, "afterSha256(bytes)", (b"abc",),
                     returns=("bytes32", "uint256", "bytes32")) == (SHA256_ABC, 32, SHA256_ABC)
    assert dual_call(harness, app, profile, "afterRipemd160(bytes)", (b"abc",),
                     returns=("bytes20", "uint256", "bytes32")) == (RIPEMD160_ABC, 32, word(RIPEMD160_ABC))
    assert dual_call(harness, app, profile, "afterRipemd160OfEmpty()",
                     returns=("bytes20", "uint256", "bytes32")) == (RIPEMD160_EMPTY, 32, word(RIPEMD160_EMPTY))
    assert dual_call(harness, app, profile, "afterEcrecover(bytes32,uint8,bytes32,bytes32)", (HASH, 27, R, S),
                     returns=("uint256", "bytes32", "bool")) == (32, word(SIGNER), True)
    assert dual_call(harness, app, profile, "afterInvalidEcrecover()",
                     returns=("uint256", "uint256", "bool")) == (32, 0, True)
