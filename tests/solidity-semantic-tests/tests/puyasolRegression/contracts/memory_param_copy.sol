// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

struct S { uint256 a; uint256 b; }

library PubLib {
    function mutate(S memory s) public pure returns (uint256) { s.a = 77; return s.a; }
}

library IntLib {
    function mutate(S memory s) internal pure returns (uint256) { s.a = 55; return s.a; }
}

// calldata -> memory parameter: the callee mutates a copy.
contract FromCalldata {
    function mutate(S memory s) internal pure returns (uint256) { s.a = 77; return s.a; }
    function run(S calldata s) external pure returns (uint256) {
        uint256 r = mutate(s); return r * 1000000 + s.a * 1000 + s.b;
    }
}

contract FromCalldataArray {
    function mutate(uint256[] memory a) internal pure returns (uint256) { a[0] = 99; return a[0]; }
    function run(uint256[] calldata a) external pure returns (uint256) {
        uint256 r = mutate(a); return r * 1000 + a[0];
    }
}

// storage -> memory parameter: the callee mutates a copy.
contract FromStorage {
    S st;
    function mutate(S memory s) internal pure returns (uint256) { s.a = 77; return s.a; }
    function run() external returns (uint256) {
        st = S(3, 4); uint256 r = mutate(st); return r * 1000000 + st.a * 1000 + st.b;
    }
}

// ABI boundaries copy memory arguments.
contract ViaSelfCall {
    function ext(S memory s) external pure returns (uint256) { s.a = 99; return s.a; }
    function run() external view returns (uint256) {
        S memory s = S(1, 2); uint256 r = this.ext(s); return r * 1000 + s.a;
    }
}

contract ViaPublicLibrary {
    function run() external pure returns (uint256) {
        S memory s = S(1, 2); uint256 r = PubLib.mutate(s); return r * 1000 + s.a;
    }
}

contract ViaSelfPointer {
    function ext(S memory s) external pure returns (uint256) { s.a = 99; return s.a; }
    function run() external view returns (uint256) {
        function(S memory) external pure returns (uint256) f = this.ext;
        S memory s = S(1, 2); uint256 r = f(s); return r * 1000 + s.a;
    }
}

// memory -> memory stays shared: the caller sees the mutation.
contract FromMemory {
    function mutate(S memory s) internal pure returns (uint256) { s.a = 77; return s.a; }
    function run() external pure returns (uint256) {
        S memory s = S(1, 2); uint256 r = mutate(s); return r * 1000 + s.a;
    }
}

// Both callers of one callee: the calldata copy and the shared memory object.
contract Mixed {
    function mutate(S memory s) internal pure returns (uint256) { s.a = 77; return s.a; }
    function run(S calldata c) external pure returns (uint256) {
        S memory m = S(1, 2);
        uint256 r = mutate(c) + mutate(m);
        return r * 1000000 + c.a * 1000 + m.a;
    }
}

// A modifier's memory parameter is its own copy of a calldata argument.
contract ViaModifier {
    uint256 seen;
    modifier touch(S memory s) { s.a = 44; seen = s.a; _; }
    function run(S calldata c) external touch(c) returns (uint256) { return seen * 1000 + c.a; }
}

// Internal library calls copy calldata like any internal call.
contract ViaInternalLibrary {
    function run(S calldata c) external pure returns (uint256) {
        uint256 r = IntLib.mutate(c); return r * 1000 + c.a;
    }
}

// A bound memory receiver is shared; its calldata source is not.
contract ViaBoundReceiver {
    using IntLib for S;
    function run(S calldata c) external pure returns (uint256) {
        S memory m = c; uint256 r = m.mutate(); return r * 1000 + m.a + c.a;
    }
}
