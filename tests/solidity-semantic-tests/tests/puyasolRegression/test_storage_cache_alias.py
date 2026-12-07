"""A local that copies a parameter keys a storage access, then is reassigned.

The storage word cache names a key's variables through single-assignment copies, so two spellings of one word
share one read. A reassigned local is not a copy of its first value: resolving it to the parameter it was
initialised from made `m[k]` before and after `k = b` the same word, and the second read returned the first
(the cache's invalidation watched the parameter, which the assignment to `k` never names). Every shape reads or
writes through `k` twice around the reassignment: read/read, write/read, a copy taken before the change, a
branch, a loop, an assembly assignment, and the array forms including write/write and read/write. Expected
values are solc's on py-evm (0.8.37, both pipelines).
"""
from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/storage_cache_alias.sol"


def test_reassigned_key_local(harness, via_ir, profile):
    app = harness.deploy(harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile]),
                         "CacheAlias", extra_funding_microalgos=2_000_000)

    def run(sig, args=(), returns=("uint256",)):
        return dual_call(harness, app, profile, sig, args, returns, extra_fee=40_000)

    two = ("uint256", "uint256")
    run("seed(uint256,uint256)", (1, 2), ())
    assert run("readRead(uint256,uint256)", (1, 2), two) == (11, 22)
    assert run("chain(uint256,uint256)", (1, 2), ("uint256",) * 3) == (11, 22, 11)
    assert run("branch(uint256,uint256,bool)", (1, 2, True), two) == (11, 22)
    assert run("branch(uint256,uint256,bool)", (1, 2, False), two) == (11, 11)
    assert run("loop(uint256,uint256)", (1, 2)) == (33,)
    assert run("asmReassign(uint256,uint256)", (1, 2), two) == (11, 22)
    assert run("arrReadRead(uint256,uint256)", (1, 2), two) == (11, 22)
    # The writes: m[1] = 5 answers m[2]; the array writes land on their own elements.
    assert run("writeRead(uint256,uint256,uint256)", (1, 2, 5)) == (22,)
    assert run("readRead(uint256,uint256)", (1, 2), two) == (5, 22)
    assert run("arrWriteRead(uint256,uint256,uint256)", (1, 2, 5)) == (22,)
    run("arrWriteWrite(uint256,uint256,uint256,uint256)", (1, 2, 8, 9), ())
    assert [run("element(uint256)", (i,)) for i in (1, 2)] == [(8,), (9,)]
    assert run("arrReadWrite(uint256,uint256,uint256)", (1, 2, 7)) == (8,)
    assert [run("element(uint256)", (i,)) for i in (1, 2)] == [(8,), (7,)]
