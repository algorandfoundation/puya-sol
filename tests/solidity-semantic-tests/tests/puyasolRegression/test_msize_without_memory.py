"""msize() in a program that touches no memory page reads the size solc's initial mstore(0x40, 0x80) gave memory:
96 from solc 0.8.38 on py-evm, under both of its code generators."""
from framework.dual import compile_app, dual_call


def test_msize_alone_reads_the_initial_memory_size(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "msize_without_memory", via_ir, profile), "MsizeWithoutMemory")
    assert dual_call(harness, app, profile, "size()") == (96,)
