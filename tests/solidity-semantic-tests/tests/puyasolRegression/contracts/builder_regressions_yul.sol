// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;
// Builder regressions: Yul locals renamed by solc's
// Disambiguator vs Solidity names; try-success variables read by Yul.
contract YulNames {
    function col(uint256 i_1) external pure returns (uint256) {
        assembly { { let i := 7 } { let i := 9 } }
        return i_1;
    }
    function colRet() external pure returns (uint256 i_1) {
        i_1 = 3;
        assembly { { let i := 7 } { let i := 9 } }
    }
    function colFn(uint256 v_1) external pure returns (uint256 r) {
        assembly {
            function f(a) -> b { b := add(a, 1) }
            { let v := f(1) r := v }
            { let v := f(2) r := add(r, v) }
        }
        r = r * 1000 + v_1;
    }
    function rec(uint256 n) external pure returns (uint256 r) {
        assembly {
            function fact(k) -> out {
                out := 1
                if gt(k, 1) { out := mul(k, fact(sub(k, 1))) leave }
            }
            r := fact(n)
        }
    }
}
contract Seven {
    function seven() external pure returns (uint8) { return 7; }
}
contract TryWord {
    function tc(Seven t) external returns (uint256 r, uint256 s) {
        try t.seven() returns (uint8 v) { assembly { r := v } s = v; } catch { r = 99; }
    }
    function tcDirty(Seven t) external returns (uint256 r, uint256 s) {
        try t.seven() returns (uint8 v) { assembly { v := 0x1ff r := v } s = v; } catch { r = 99; }
    }
}
