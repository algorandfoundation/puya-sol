"""An enum value outside its type's range that is already in storage (assembly writes 7 into an enum of three
members, as an upgrade that removed members would leave it).

solc checks the value where it is used: converted, compared, returned, ABI-encoded, copied into a memory struct or
array, or served by a getter. Those panic 0x21 here too. The compiler checks at the read (documented in
docs/src/content/docs/evm/other-entries.md), so a read whose value is only kept in a local, copied to another local
or passed to a function that ignores it panics here and returns on solc. A neighbour of the value in its storage word
reads and writes as on solc, and a write over the value needs no valid old value.

Values from solc 0.8.39 on py-evm, the same under both code generators."""
import pytest
from framework.dual import compile_app, invoke
from framework.revert import Panic

USED = ("converted()", "compared()", "returned()", "encoded()", "memberCompared()", "localConverted()",
        "localCompared()", "structToMemory()", "structToMemoryNeighbour()", "arrayToMemory()", "getter()")
# call, what solc returns
READ_ONLY = (("statement()", 1), ("kept()", 1), ("keptFromMapping()", 1), ("keptFromArray()", 1),
             ("keptFromStorageStruct()", 1), ("copiedLocal()", 1), ("passedIgnored()", 5), ("localPassedIgnored()", 5))
# in this order: the last three write
SAME = (("neighbour()", 5), ("validElement()", 1), ("writeNeighbour()", 0x0907), ("overwrite()", 1), ("clear()", 0))


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_an_out_of_range_enum_in_storage_panics_where_it_is_read(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "storage_enum_out_of_range", via_ir, profile), "StorageEnumOutOfRange")
    invoke(harness, app, profile, "setup()", returns=())
    for call in USED:
        invoke(harness, app, profile, call, reverts=Panic(0x21))
    # solc returns the value in the table; the read's check panics first
    for call, _solc in READ_ONLY:
        invoke(harness, app, profile, call, reverts=Panic(0x21))
    wrong = [(call, got, value) for call, value in SAME if (got := invoke(harness, app, profile, call)) != (value,)]
    assert not wrong, wrong
