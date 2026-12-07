"""--evm-version takes solc's names and default (osaka) and refuses the experimental later versions, as solc does
outside its experimental mode. Expectations: solc 0.8.38 (1835d247) on the same sources."""

import pytest

from framework.dual import compile_source

CLZ = "contract C { function f(uint256 x) external pure returns (uint256 r) { assembly { r := clz(x) } } }"
YUL_NAME = "contract C { function f() external pure returns (uint256 r) { assembly { let clz := 1 r := clz } } }"


@pytest.mark.parametrize("version", ["amsterdam", "@future"])
def test_experimental_versions_are_refused(tmp_path, version):
    result, _, _ = compile_source(tmp_path, "contract C {}", extra=("--evm-version", version))
    assert result.returncode != 0
    assert f"EVM version '{version}' is experimental" in result.stdout + result.stderr


@pytest.mark.parametrize("source,version,compiles", [
    (CLZ, None, True), (CLZ, "prague", False), (YUL_NAME, None, False), (YUL_NAME, "prague", True)],
    ids=["clz-default", "clz-prague", "yul-name-default", "yul-name-prague"])
def test_default_is_osaka(tmp_path, source, version, compiles):
    """Under osaka `clz` is an instruction, so it is no Yul name; before osaka (prague), the reverse."""
    result, _, _ = compile_source(tmp_path, source, extra=("--evm-version", version) if version else ())
    assert (result.returncode == 0) == compiles, result.stdout + result.stderr
