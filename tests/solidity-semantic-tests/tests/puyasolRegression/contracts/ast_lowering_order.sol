// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// ast/ lowering: loop narrowing, operand order and memory references.
contract AstLoops {
    /// A narrowed while counter that assembly reads after the loop.
    function whileAsm(uint64 n) external pure returns (uint256 r) {
        uint256 i = 0;
        while (i < n) { i++; }
        assembly { r := i }
    }

    /// A for counter whose literal step passes 2^64 on the second step.
    function hugeStep(uint64 n) external pure returns (uint256 c) {
        for (uint256 i = 2**63 - 1; i < n; i += 2**63 - 1) c++;
    }
}

contract AstOperands {
    struct St { uint256[] a; uint256 b; }

    string sig = "f(uint256)";
    uint256[] arr;
    bytes bs = hex"0102";

    function setSig() internal returns (uint256) { sig = "g(uint256)"; return 1; }
    function grow() internal returns (uint256) { arr.push(7); return 1; }

    /// The signature is hashed after the arguments ran.
    function encodeSig() external returns (bytes memory) { return abi.encodeWithSignature(sig, setSig()); }

    /// Legacy copies a storage argument as it is evaluated, via-IR after every argument.
    function structCopy() external returns (uint256) {
        delete arr;
        arr.push(1);
        St memory s = St(arr, grow());
        return s.a.length;
    }

    function bytesWrite(uint256 i, bytes1 v) external returns (bytes memory) {
        bs[i] = v;
        bs[i] |= 0x10;
        return bs;
    }

    function bytesDelete(uint256 i) external returns (bytes memory) {
        delete bs[i];
        return bs;
    }
}

contract AstTuples {
    struct Inner { uint256 x; }
    struct Outer { Inner inner; }

    function bump(Inner memory i) internal pure returns (uint256) { i.x = 5; return 0; }

    /// `m` is the object it named when its component ran: bump's write shows, the rebind does not.
    function heldLocal() external pure returns (Inner memory, uint256, Inner memory) {
        Inner memory m; m.x = 1;
        Inner memory t; t.x = 2;
        return (m, bump(m), m = t);
    }

    function heldMember() external pure returns (Inner memory, Inner memory) {
        Outer memory s; s.inner.x = 1;
        Inner memory t; t.x = 2;
        return (s.inner, s.inner = t);
    }
}

interface IPair { function get() external returns (uint256[] memory, bytes memory); }

contract AstPair is IPair {
    function get() external pure returns (uint256[] memory r, bytes memory b) {
        r = new uint256[](1);
        r[0] = 3;
        b = hex"aa";
    }
}

contract AstTry {
    /// A success parameter is a memory reference: `q` aliases `r`.
    function aliasResult(IPair p) external returns (uint256) {
        try p.get() returns (uint256[] memory r, bytes memory) {
            uint256[] memory q = r;
            q[0] = 7;
            return r[0];
        } catch {
            return 1;
        }
    }
}
