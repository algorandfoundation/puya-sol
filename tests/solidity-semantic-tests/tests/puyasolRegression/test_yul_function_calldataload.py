"""`calldataload` at a constant offset inside a Yul function reads the calldata of the assembly block the function is
defined in: a word inside the parameters' head, the first word (selector and the start of the first parameter), a
word across the end of the calldata and one past it (zero-padded), the offset and length words of a `bytes`
parameter, and a public function that reads its caller's calldata when it is called internally.
Expectations: solc 0.8.38 on an EVM."""
import pytest

from framework.dual import compile_app, dual_call

UINT256 = ("uint256",)

YUL_FUNCTION_CALLDATALOAD = (  # signature, arguments, result types, results
    ("inBlock(uint256,uint256)", (5, 7), UINT256, (26,)),
    ("inBlock(uint256,uint256)", (0x1122334455667788990011223344556677889900112233445566778899001122, 2**256 - 3),
     UINT256, (0x1122334455667788990011223344556677889900112233445566778899001119,)),
    ("inFunction(uint256,uint256)", (5, 7), UINT256, (26,)),
    ("inFunction(uint256,uint256)", (0x1122334455667788990011223344556677889900112233445566778899001122, 2**256 - 3),
     UINT256, (0x1122334455667788990011223344556677889900112233445566778899001119,)),
    ("nested(uint256,uint256)", (5, 7), UINT256, (24,)),
    ("nested(uint256,uint256)", (0x1122334455667788990011223344556677889900112233445566778899001122, 2**256 - 3),
     UINT256, (0x22446688aaccef11320022446688aaccef11320022446688aaccef113200223e,)),
    ("firstWord(uint256)", (5,), UINT256, (0,)),
    ("firstWord(uint256)", (0x1122334455667788990011223344556677889900112233445566778899001122,), UINT256,
     (0x11223344556677889900112233445566778899001122334455667788,)),
    ("acrossEnd(uint256)", (5,), UINT256, (0x500000000000000000000000000000000,)),
    ("acrossEnd(uint256)", (0x1122334455667788990011223344556677889900112233445566778899001122,), UINT256,
     (0x7788990011223344556677889900112200000000000000000000000000000000,)),
    ("pastEnd(uint256)", (5,), UINT256, (5,)),
    ("pastEnd(uint256)", (0x1122334455667788990011223344556677889900112233445566778899001122,), UINT256,
     (0x1122334455667788990011223344556677889900112233445566778899001122,)),
    ("noArguments()", (), UINT256, (0,)),
    ("dynamicHead(uint256,bytes)", (5, bytes.fromhex("010203")), UINT256, (64003,)),
    ("dynamicHead(uint256,bytes)", (0x1122334455667788990011223344556677889900112233445566778899001122, b""), UINT256,
     (64000,)),
    ("shared(uint256)", (9,), UINT256, (9,)),
    ("throughShared(uint256,uint256)", (5, 7), UINT256, (10,)),
)


RUNS = (  # ABI profile, via-IR
    pytest.param("arc4", True, id="arc4-via-ir"),
    pytest.param("arc4", False, id="arc4-legacy"),
    pytest.param("evm", True, id="evm-via-ir"),
)


@pytest.mark.parametrize("profile, via_ir", RUNS)
def test_yul_function_calldataload(harness, profile, via_ir):
    app = harness.deploy(compile_app(harness, "yul_function_calldataload", via_ir, profile), "YulFunctionCalldataLoad")
    wrong = []
    for sig, args, kinds, values in YUL_FUNCTION_CALLDATALOAD:
        try:
            got = dual_call(harness, app, profile, sig, args, kinds)
        except Exception as error:  # the harness raises on another outcome than the row's
            got = f"{type(error).__name__}: {error}"[:300]
        if got != values:
            wrong.append((sig, args, got, values))
    assert not wrong, (len(wrong), wrong[:20])
