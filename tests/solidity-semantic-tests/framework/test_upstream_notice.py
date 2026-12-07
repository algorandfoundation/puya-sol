"""UPSTREAM.txt, the notice of which mirrored contracts are copies of solc's tests and which are modified, matches the
contracts and the solc tests of the pinned submodule."""

from framework import upstream_notice


def test_upstream_notice_is_current():
    assert upstream_notice.UPSTREAM.is_dir(), "the solidity submodule is not checked out"
    assert upstream_notice.NOTICE_LIST.read_text() == upstream_notice.render(), (
        "UPSTREAM.txt is stale: python3 -m framework.upstream_notice --write")
