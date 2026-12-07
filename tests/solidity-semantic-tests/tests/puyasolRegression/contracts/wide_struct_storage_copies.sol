// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Storage->memory copy of an array of a scalar-only struct of 100 words
contract VBig {
    struct Big { uint256 f0; uint256 f1; uint256 f2; uint256 f3; uint256 f4; uint256 f5; uint256 f6; uint256 f7; uint256 f8; uint256 f9; uint256 f10; uint256 f11; uint256 f12; uint256 f13; uint256 f14; uint256 f15; uint256 f16; uint256 f17; uint256 f18; uint256 f19; uint256 f20; uint256 f21; uint256 f22; uint256 f23; uint256 f24; uint256 f25; uint256 f26; uint256 f27; uint256 f28; uint256 f29; uint256 f30; uint256 f31; uint256 f32; uint256 f33; uint256 f34; uint256 f35; uint256 f36; uint256 f37; uint256 f38; uint256 f39; uint256 f40; uint256 f41; uint256 f42; uint256 f43; uint256 f44; uint256 f45; uint256 f46; uint256 f47; uint256 f48; uint256 f49; uint256 f50; uint256 f51; uint256 f52; uint256 f53; uint256 f54; uint256 f55; uint256 f56; uint256 f57; uint256 f58; uint256 f59; uint256 f60; uint256 f61; uint256 f62; uint256 f63; uint256 f64; uint256 f65; uint256 f66; uint256 f67; uint256 f68; uint256 f69; uint256 f70; uint256 f71; uint256 f72; uint256 f73; uint256 f74; uint256 f75; uint256 f76; uint256 f77; uint256 f78; uint256 f79; uint256 f80; uint256 f81; uint256 f82; uint256 f83; uint256 f84; uint256 f85; uint256 f86; uint256 f87; uint256 f88; uint256 f89; uint256 f90; uint256 f91; uint256 f92; uint256 f93; uint256 f94; uint256 f95; uint256 f96; uint256 f97; uint256 f98; uint256 f99; }
    Big[] big;
    function fill(uint256 base) external {
        Big storage b = big.push();
        b.f0 = base + 0;
        b.f1 = base + 1;
        b.f2 = base + 2;
        b.f3 = base + 3;
        b.f4 = base + 4;
        b.f5 = base + 5;
        b.f6 = base + 6;
        b.f7 = base + 7;
        b.f8 = base + 8;
        b.f9 = base + 9;
        b.f10 = base + 10;
        b.f11 = base + 11;
        b.f12 = base + 12;
        b.f13 = base + 13;
        b.f14 = base + 14;
        b.f15 = base + 15;
        b.f16 = base + 16;
        b.f17 = base + 17;
        b.f18 = base + 18;
        b.f19 = base + 19;
        b.f20 = base + 20;
        b.f21 = base + 21;
        b.f22 = base + 22;
        b.f23 = base + 23;
        b.f24 = base + 24;
        b.f25 = base + 25;
        b.f26 = base + 26;
        b.f27 = base + 27;
        b.f28 = base + 28;
        b.f29 = base + 29;
        b.f30 = base + 30;
        b.f31 = base + 31;
        b.f32 = base + 32;
        b.f33 = base + 33;
        b.f34 = base + 34;
        b.f35 = base + 35;
        b.f36 = base + 36;
        b.f37 = base + 37;
        b.f38 = base + 38;
        b.f39 = base + 39;
        b.f40 = base + 40;
        b.f41 = base + 41;
        b.f42 = base + 42;
        b.f43 = base + 43;
        b.f44 = base + 44;
        b.f45 = base + 45;
        b.f46 = base + 46;
        b.f47 = base + 47;
        b.f48 = base + 48;
        b.f49 = base + 49;
        b.f50 = base + 50;
        b.f51 = base + 51;
        b.f52 = base + 52;
        b.f53 = base + 53;
        b.f54 = base + 54;
        b.f55 = base + 55;
        b.f56 = base + 56;
        b.f57 = base + 57;
        b.f58 = base + 58;
        b.f59 = base + 59;
        b.f60 = base + 60;
        b.f61 = base + 61;
        b.f62 = base + 62;
        b.f63 = base + 63;
        b.f64 = base + 64;
        b.f65 = base + 65;
        b.f66 = base + 66;
        b.f67 = base + 67;
        b.f68 = base + 68;
        b.f69 = base + 69;
        b.f70 = base + 70;
        b.f71 = base + 71;
        b.f72 = base + 72;
        b.f73 = base + 73;
        b.f74 = base + 74;
        b.f75 = base + 75;
        b.f76 = base + 76;
        b.f77 = base + 77;
        b.f78 = base + 78;
        b.f79 = base + 79;
        b.f80 = base + 80;
        b.f81 = base + 81;
        b.f82 = base + 82;
        b.f83 = base + 83;
        b.f84 = base + 84;
        b.f85 = base + 85;
        b.f86 = base + 86;
        b.f87 = base + 87;
        b.f88 = base + 88;
        b.f89 = base + 89;
        b.f90 = base + 90;
        b.f91 = base + 91;
        b.f92 = base + 92;
        b.f93 = base + 93;
        b.f94 = base + 94;
        b.f95 = base + 95;
        b.f96 = base + 96;
        b.f97 = base + 97;
        b.f98 = base + 98;
        b.f99 = base + 99;
    }
    function t() external view returns (uint256, uint256, uint256, uint256, uint256) {
        Big[] memory m = big;
        return (m[1].f27, m[1].f28, m[1].f91, m[1].f92, m[1].f99);
    }
}

// Dirty bool / enum lanes written from Yul (per-word storage)
contract VDirty {
    enum Col { R, G, B }
    struct S { Col c; uint8 k; }
    event Ev(S s);
    S s;
    S s2;
    Col public pc;
    bool[] bs;
    Col[] cs;
    function poke() external {
        bs.push(true); bs.push(true);
        cs.push(Col.R); cs.push(Col.R); cs.push(Col.R);
        assembly {
            sstore(s.slot, 0x0b03)
            sstore(pc.slot, 4)
            mstore(0, bs.slot)
            sstore(keccak256(0, 32), 0x0301)
            mstore(0, cs.slot)
            sstore(keccak256(0, 32), 0x050100)
        }
    }
    function copyK() external view returns (uint256) { S memory m = s; return m.k; }
    function getS() external view returns (S memory) { return s; }
    function emitS() external returns (uint256) { emit Ev(s); return 1; }
    function stoSto() external returns (uint256) { s2 = s; return s2.k; }
    function cmpOnly() external view returns (uint256) { return s.c == Col.R ? 1 : 2; }
    function boolLane() external view returns (uint256 w) { bool[] memory m = bs; assembly { w := mload(add(m, 64)) } }
    function boolTyped() external view returns (uint256) { return bs[1] ? 1 : 0; }
    function enumCopy() external view returns (uint256) { Col[] memory m = cs; return m.length; }
}

// A huge static array member of a storage struct, indexed
contract VHuge {
    struct S { uint256 head; uint256[2**40] big; uint256 tail; }
    S s;
    function put(uint256 i, uint256 v) external { s.big[i] = v; s.tail = v + 1; }
    function get(uint256 i) external view returns (uint256, uint256) { return (s.big[i], s.tail); }
}
