"""Storage references the named layout could not bind in place.

- A fixed-struct array element passed as `S storage` was read at the start of the array box
  (getId -> 93731167244648448, EVM 652); elements of arrays of dynamic structs and of arrays that
  were not a whole box were refused.
- A returned storage reference passed on wrote a phantom box named by the struct bytes.
- `S storage p = c ? arr[0] : arr[1]` and storage tuple declarations were value copies
  (102 vs EVM 5002; 0 vs 34).
- `S storage r = getS(); r.x = 7` crashed the compiler.
Slot storage binds every shape to a slot handle and matches EVM (legacy and via-IR solc 0.8.34).
"""
import pytest

from framework import as_int

REFUSED = "puyasolRegression/contracts/storage_ref_refused.sol"
SUPPORTED = "puyasolRegression/contracts/storage_ref_supported.sol"


@pytest.mark.parametrize("name,args,expected", [
    ("DynamicElement", [], 317),
    ("NonBoxElement", [], 4),
    ("ReturnedRefPassedOn", [], 914),
    ("ElementConditional", [True], 5002),
    ("ElementConditional", [False], 150),
    ("TupleDeclaration", [], 34),
    ("ReturnedRefWrite", [], 7),
])
def test_slot_layout_matches_evm(harness, name, args, expected):
    app = harness.deploy(harness.compile(REFUSED), name, extra_funding_microalgos=3_000_000)
    sig = "run(bool)" if args else "run()"
    assert as_int(harness.call(app, sig, *args, extra_fee=5_000).abi_return) == expected


@pytest.mark.parametrize("name,expected", [("ElementRead", 652), ("ElementWrite", 692), ("ReturnedRefRead", 3)])
def test_supported_shapes(harness, name, expected):
    app = harness.deploy(harness.compile(SUPPORTED), name, extra_funding_microalgos=3_000_000)
    assert as_int(harness.call(app, "run()", extra_fee=5_000).abi_return) == expected
