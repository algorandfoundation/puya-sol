// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Yul loops with break, continue and leave, switches, recursion, evaluation order of arguments, functions that halt,
// nested scopes and typed variables.
contract YulControlFlowAndFunctions {
    function loop1(uint256 n) external pure returns (uint256 r) {
        assembly {
            for { let i := 0 } lt(i, n) { i := add(i, 1) } {
                if iszero(mod(i, 3)) { continue }
                if eq(i, 7) { break }
                r := add(r, i)
            }
        }
    }
    function loop2(uint256 n) external pure returns (uint256 r) {
        assembly {
            function f(a) -> b { b := 1 if gt(a, 4) { leave } b := mul(a, 2) for { let k := 0 } lt(k, a) { k := add(k, 1) } { if eq(k, 2) { leave } b := add(b, 1) } b := add(b, 100) }
            for { let i := 0 } lt(i, n) { i := add(i, 1) } {
                for { let j := 0 } lt(j, n) { j := add(j, 1) } {
                    if gt(j, i) { break }
                    if eq(j, 1) { continue }
                    r := add(r, f(add(i, j)))
                }
            }
        }
    }
    function sw(uint256 x) external pure returns (uint256 r) {
        assembly {
            switch x
            case 0 { r := 10 }
            case 0x01 { r := 11 }
            case 2 { r := 12 }
            case "a" { r := 13 }
            case 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff { r := 14 }
            case 0x10000000000000000 { r := 15 }
            default { r := 99 }
        }
    }
    function sw2(uint256 a, uint256 b) external pure returns (uint256 r) {
        assembly {
            switch lt(a, b) case 0 { r := 1 } case 1 { r := 2 }
            switch iszero(a) case 1 { r := add(r, 10) } default { r := add(r, 20) }
            switch calldatasize() case 68 { r := add(r, 100) } default { r := add(r, 200) }
            switch byte(31, b) case 0x41 { r := add(r, 1000) }
            switch a default { r := add(r, 10000) }
            switch true case 1 { r := add(r, 100000) } default { r := add(r, 200000) }
        }
    }
    function rec(uint256 n) external pure returns (uint256 r, uint256 s) {
        assembly {
            function fib(k) -> a, b { switch k case 0 { a := 0 b := 1 } default { let x, y := fib(sub(k, 1)) a := y b := add(x, y) } }
            function fact(k) -> v { v := 1 if gt(k, 1) { v := mul(k, fact(sub(k, 1))) } }
            r, s := fib(n)
            s := add(s, fact(n))
            let p, q := fib(3)
            q, p := fib(add(p, q))
            r := add(r, mul(1000000, add(mul(p, 1000), q)))
        }
    }
    function order() external returns (uint256 r) {
        assembly {
            function tick(v) -> o { let c := sload(0) o := add(mul(c, 10), v) sstore(0, add(c, 1)) }
            r := add(mul(tick(1), 1000000), add(mul(tick(2), 1000), tick(3)))
            sstore(0, 0)
        }
    }
    function order2(uint256 x) external pure returns (uint256 r) {
        assembly {
            function w(v) -> o { mstore(0, v) o := v }
            mstore(0, 5)
            r := add(mul(mload(0), 100), w(x))
            r := add(mul(r, 1000), add(mul(w(7), 10), mload(0)))
            mstore(0x20, 9)
            r := add(mul(r, 1000), add(mul(keccak256(0, 0x40), 0), add(w(3), mload(0x20))))
            mstore(0, 11)
            let h1 := keccak256(0, 0x20)
            pop(w(12))
            let h2 := keccak256(0, 0x20)
            r := add(r, eq(h1, h2))
        }
    }
    function loop3(uint256 n) external returns (uint256 r) {
        assembly {
            function next() -> v { v := sload(0) sstore(0, add(v, 1)) }
            sstore(0, 0)
            for { } lt(next(), n) { r := add(r, 1) } {
                if eq(mod(sload(0), 2), 0) { continue }
                r := add(r, 100)
            }
            r := add(mul(r, 1000), sload(0))
            sstore(0, 0)
        }
    }
    function halt(uint256 mode) external returns (uint256 r) {
        r = 7;
        assembly {
            function stopper(m) -> o { o := 1 if eq(m, 1) { mstore(0, 0x1234) return(0, 0x20) } if eq(m, 2) { stop() } if eq(m, 3) { mstore(0, 0xdead) revert(0, 0x20) } if eq(m, 4) { invalid() } o := 2 }
            function outer(m) -> o { for { let i := 0 } lt(i, 3) { i := add(i, 1) } { o := add(o, stopper(mul(m, eq(i, 1)))) } }
            sstore(1, add(sload(1), 1))
            r := outer(mode)
        }
        r += 1000;
    }
    function slot1() external view returns (uint256 r) { assembly { r := sload(1) } }
    function scopes(uint256 x) external pure returns (uint256 r) {
        assembly {
            function v(a) { if a { leave } mstore(0, 77) }
            { let y := add(x, 1) r := y }
            { let y := mul(x, 2) r := add(r, y) }
            { let y r := add(r, y) }
            mstore(0, 1) v(x) r := add(mul(r, 100), mload(0))
            let z
            for { let y := 5 } gt(y, 0) { y := sub(y, 1) } { z := add(z, y) }
            for { let y := 3 } gt(y, 0) { y := sub(y, 1) } { z := add(z, mul(y, 100)) }
            r := add(mul(r, 10000), z)
        }
    }
    function conds(uint256 a, bytes32 b, address c, bool d, uint8 e) external pure returns (uint256 r) {
        assembly {
            if a { r := add(r, 1) }
            if b { r := add(r, 10) }
            if c { r := add(r, 100) }
            if d { r := add(r, 1000) }
            if e { r := add(r, 10000) }
            if lt(a, 5) { r := add(r, 100000) }
            if calldatasize() { r := add(r, 1000000) }
            if returndatasize() { r := add(r, 10000000) }
        }
    }
    function typed(uint256 a, uint256 b) external view returns (uint256 r) {
        assembly {
            r := add(lt(a, b), 1)
            r := add(mul(r, 3), mul(gt(a, b), a))
            r := xor(r, byte(31, lt(a, b)))
            r := xor(r, not(lt(a, b)))
            r := add(r, shl(1, lt(a, b)))
            r := xor(r, sub(0, lt(a, b)))
            r := add(r, signextend(0, eq(a, a)))
            r := add(r, and(lt(a, b), 1))
            r := add(r, or(iszero(a), 2))
            r := add(r, xor(lt(a, b), gt(a, b)))
            r := add(r, iszero(lt(a, b)))
            r := add(r, eq(lt(a, b), 1))
            r := add(r, sar(1, iszero(a)))
            r := xor(r, sdiv(lt(a, b), not(0)))
            r := add(r, exp(2, lt(a, b)))
            r := add(r, exp(lt(a, b), 2))
            r := add(r, addmod(lt(a, b), 1, 2))
            r := add(r, sub(calldatasize(), 4))
            r := xor(r, mul(calldatasize(), not(0)))
            r := add(r, shl(calldatasize(), 1))
            r := add(r, byte(sub(calldatasize(), 37), a))
            r := xor(r, signextend(returndatasize(), a))
            r := xor(r, not(returndatasize()))
            r := xor(r, sdiv(calldatasize(), not(0)))
            r := add(r, lt(returndatasize(), a))
            r := add(r, slt(calldatasize(), a))
            r := add(r, exp(calldatasize(), 2))
            r := add(r, mod(a, calldatasize()))
            r := add(r, div(b, lt(a, b)))
            r := add(r, smod(a, iszero(b)))
            r := add(r, mulmod(a, b, calldatasize()))
            mstore(0, lt(a, b)) mstore(0x20, calldatasize())
            r := xor(r, keccak256(0, 0x40))
            r := add(r, mload(mul(0x20, lt(a, b))))
            mstore8(0, gt(a, b))
            r := add(r, mload(0))
            r := add(r, iszero(calldatasize()))
            r := add(r, eq(calldatasize(), 68))
            r := add(r, gt(calldatasize(), lt(a, b)))
            r := add(r, sload(lt(a, b)))
            r := add(r, tload(calldatasize()))
            r := add(r, calldataload(lt(a, b)))
            r := add(r, calldataload(returndatasize()))
        }
    }
}
