"""`data.push()` on storage bytes as the destination of a compound assignment, a `delete` and a tuple assignment.

solc adds a zero byte and assigns to it, and the right-hand side runs before the push: `data.push() |= data[0]` on
empty bytes panics 0x32, and a call on the right that pushes too lands its byte first. Each function starts from the
`n` bytes 0x10, 0x11, ...; the lengths lie on both sides of the 31 bytes that storage keeps in one slot. Results are
solc 0.8.38's on py-evm, the same under both of its code generators.
"""
from framework.dual import compile_app
from framework.evm import evm_call
from framework.revert import Panic

LENGTHS = (0, 1, 30, 31, 32, 33)
TAILS = (  # function, then the bytes it leaves after the first n
    ("orPush", b"\x05"),
    ("andPush", b"\x00"),
    ("xorPush", b"\xff"),
    ("shlPush", b"\x00"),
    ("shrPush", b"\x00"),
    ("deletePush", b"\x00"),
    ("twice", b"\x01\x02"),
)


def start(n):
    return bytes(0x10 + i for i in range(n))


def test_bytes_push_as_a_destination(harness, via_ir):
    app = harness.deploy(compile_app(harness, "evm/bytes_push_destinations", via_ir, "evm"), "BytesPushDestinations")

    def call(signature, arguments, returns):
        return evm_call(harness, app, signature, arguments, returns, extra_fee=60_000, budget_pool=12)

    for n in LENGTHS:
        for function, tail in TAILS:
            assert call(function + "(uint256)", (n,), ("bytes",)) == (start(n) + tail,), (function, n)
        assert call("tuplePush(uint256)", (n,), ("bytes", "uint256")) == (start(n) + b"\x07", 9), n
        assert call("valueOf(uint256)", (n,), ("bytes", "bytes1")) == (start(n) + b"\x05", b"\x05"), n
    # The right-hand side first: an element read sees the bytes before the push, and a call's own push lands first.
    evm_call(harness, app, "fromElement(uint256)", (0,), reverts=Panic(0x32))
    for count, n in enumerate((1, 31, 32), 1):
        assert call("fromElement(uint256)", (n,), ("bytes",)) == (start(n) + b"\x10",), n
        assert call("fromCall(uint256)", (n,), ("bytes", "uint256")) == (start(n) + b"\x77\x01", count), n
    assert call("castPush()", (), ("string",)) == ("abA",)
