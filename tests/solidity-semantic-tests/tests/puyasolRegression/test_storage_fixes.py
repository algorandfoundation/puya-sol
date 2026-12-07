"""Storage fixes; expectations from legacy solc 0.8.34 on py-evm.

`ma.push()` on a mapping array returned slot 0; function pointers passed storage
arguments by value and could not return storage references; SR1 a slot in [2^16, 2^64) had
two box views; SR4 selfdestruct could not close an account holding boxes. SR2 a constant slot
inside a far object and SR3 an object of 2^64+ slots addressed other boxes; SR5 writing zero to
unwritten storage allocated boxes.
"""
SOURCE = "puyasolRegression/contracts/storage_fixes.sol"


def test_mapping_array_push_returns_the_new_element(harness):
    app = harness.deploy(harness.compile(SOURCE), "MappingArrayPush")
    harness.call(app, "set()")
    assert harness.call(app, "get(uint256)", 1).abi_return == [3, 5, 6, 7, 0, 0]


def test_function_pointers_carry_storage_references(harness):
    app = harness.deploy(harness.compile(SOURCE), "StoragePointerCalls")
    harness.call(app, "set()")
    assert harness.call(app, "get(uint256)", 0).abi_return == [2, 3, 100, 2, 3]
    assert harness.call(app, "get(uint256)", 1).abi_return == [2, 3, 12, 2, 3]
    assert harness.call(app, "get(uint256)", 2).abi_return == [2, 3, 5, 2, 3]


def test_mid_region_slot_has_one_view(harness):
    app = harness.deploy(harness.compile(SOURCE), "MidRegionRepoint")
    harness.call(app, "setViaPtr(uint256)", 7)
    harness.call(app, "setA(uint256)", 1)
    assert harness.call(app, "get()").abi_return == [1, 7]


def test_selfdestruct_pays_out_with_storage_boxes(harness):
    from algosdk import account
    app = harness.deploy(harness.compile(SOURCE), "DestructWithStorage", extra_funding_microalgos=1_000_000)
    harness.call(app, "set()")
    algod = harness.localnet.algod
    _, beneficiary = account.generate_account()
    before = algod.account_info(app.app_addr)
    harness.call(app, "kill(address)", beneficiary, extra_fee=2_000)
    # The boxes keep the account open: everything above its minimum is paid out.
    assert algod.account_info(beneficiary)["amount"] == before["amount"] - before["min-balance"]
    assert harness.call(app, "get()").abi_return == [1, 6]


def test_constant_slot_inside_far_object(harness):
    app = harness.deploy(harness.compile(SOURCE), "FarConstantSlot")
    harness.call(app, "set(uint256)", 7)
    assert harness.call(app, "getAsm()").abi_return == 7
    harness.call(app, "setAsm(uint256)", 9)
    assert harness.call(app, "getB()").abi_return == 9


def test_object_of_2_64_slots_keeps_evm_slots(harness):
    app = harness.deploy(harness.compile(SOURCE), "HugeArray")
    assert harness.call(app, "slotOf()").abi_return == 2 ** 64
    harness.call(app, "set(uint256)", 5)
    assert harness.call(app, "getAsm()").abi_return == 5


def test_zero_writes_allocate_nothing(harness):
    app = harness.deploy(harness.compile(SOURCE), "ZeroWrites")
    boxes = lambda: harness.localnet.algod.application_boxes(app.app_id).get("boxes", [])
    harness.call(app, "clear(uint256)", 5)
    assert boxes() == []
    harness.call(app, "set(uint256)", 5)
    assert harness.call(app, "get(uint256)", 5).abi_return == [1, 2]
    harness.call(app, "clear(uint256)", 5)
    assert harness.call(app, "get(uint256)", 5).abi_return == [0, 0]
