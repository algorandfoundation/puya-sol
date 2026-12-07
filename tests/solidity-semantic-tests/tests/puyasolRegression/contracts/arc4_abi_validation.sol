// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// ABI boundary validation (ARC4 profile).
// AbiReturnCaller decodes a foreign app's return record through a typed call,
// a try and a routed low-level call (raw*: the call alone never rejects the
// reply); AbiEntryArgs takes nested bools, packed bool arrays and enums at its
// entries and constructor.

enum Abc { A, B, C }
struct Flagged { uint8 x; bool b; }
struct Picked { uint16 y; Abc e; }
type Flag is bool;

interface Evil {
	function rBool() external returns (bool);
	function rBytes() external returns (bytes memory);
	function rU32() external returns (uint32);
	function rFlagged() external returns (Flagged memory);
	function rPicked() external returns (Picked memory);
	function rI8() external returns (int8);
	function rI128() external returns (int128);
	function rStrings() external returns (string[] memory);
	function rFlags() external returns (Flag[] memory);
}

contract AbiReturnCaller {
	function bit(bool v) internal pure returns (uint256) { return v ? 1 : 2; }
	function flagged(Flagged memory f) internal pure returns (uint256) { return (f.b ? 1000 : 0) + f.x; }
	function picked(Picked memory p) internal pure returns (uint256) { return uint256(p.y) * 10 + uint8(p.e); }
	function signed(int256 v) internal pure returns (uint256) { return uint256(v); }
	function flags(Flag[] memory f) internal pure returns (uint256) { return f.length * 10 + (f.length > 0 && Flag.unwrap(f[0]) ? 1 : 0); }
	function strings(string[] memory s) internal pure returns (uint256) {
		uint256 total = s.length * 1000;
		for (uint256 i = 0; i < s.length; ++i) total += bytes(s[i]).length;
		return total;
	}

	function tBool(Evil e) external returns (uint256) { return bit(e.rBool()); }
	function tBytes(Evil e) external returns (uint256) { return e.rBytes().length; }
	function tU32(Evil e) external returns (uint256) { return e.rU32(); }
	function tFlagged(Evil e) external returns (uint256) { return flagged(e.rFlagged()); }
	function tPicked(Evil e) external returns (uint256) { return picked(e.rPicked()); }
	function tI8(Evil e) external returns (uint256) { return signed(e.rI8()); }
	function tI128(Evil e) external returns (uint256) { return signed(e.rI128()); }
	function tStrings(Evil e) external returns (uint256) { return strings(e.rStrings()); }
	function tFlags(Evil e) external returns (uint256) { return flags(e.rFlags()); }
	function pBool(Evil e) external returns (uint256) {
		function() external returns (bool) f = e.rBool;
		return bit(f());
	}
	// The result is decoded (and validated) even when it is not read.
	function tIgnored(Evil e) external returns (uint256) { e.rBool(); return 7; }

	function yBool(Evil e) external returns (uint256) { try e.rBool() returns (bool v) { return bit(v); } catch { return 9; } }
	function yBytes(Evil e) external returns (uint256) { try e.rBytes() returns (bytes memory v) { return v.length; } catch { return 9; } }
	function yU32(Evil e) external returns (uint256) { try e.rU32() returns (uint32 v) { return v; } catch { return 9; } }
	function yFlagged(Evil e) external returns (uint256) { try e.rFlagged() returns (Flagged memory v) { return flagged(v); } catch { return 9; } }
	function yPicked(Evil e) external returns (uint256) { try e.rPicked() returns (Picked memory v) { return picked(v); } catch { return 9; } }
	function yI8(Evil e) external returns (uint256) { try e.rI8() returns (int8 v) { return signed(v); } catch { return 9; } }
	function yI128(Evil e) external returns (uint256) { try e.rI128() returns (int128 v) { return signed(v); } catch { return 9; } }
	function yStrings(Evil e) external returns (uint256) { try e.rStrings() returns (string[] memory v) { return strings(v); } catch { return 9; } }
	function yFlags(Evil e) external returns (uint256) { try e.rFlags() returns (Flag[] memory v) { return flags(v); } catch { return 9; } }

	// Routed: the ARC4 method named by abi.encodeCall in the call itself.
	function lBool(Evil e) external returns (uint256) {
		(bool ok, bytes memory r) = address(e).call(abi.encodeCall(Evil.rBool, ()));
		require(ok);
		return bit(abi.decode(r, (bool)));
	}
	function lBytes(Evil e) external returns (uint256) {
		(bool ok, bytes memory r) = address(e).call(abi.encodeCall(Evil.rBytes, ()));
		require(ok);
		return abi.decode(r, (bytes)).length;
	}
	function lU32(Evil e) external returns (uint256) {
		(bool ok, bytes memory r) = address(e).call(abi.encodeCall(Evil.rU32, ()));
		require(ok);
		return abi.decode(r, (uint32));
	}
	function lFlagged(Evil e) external returns (uint256) {
		(bool ok, bytes memory r) = address(e).call(abi.encodeCall(Evil.rFlagged, ()));
		require(ok);
		return flagged(abi.decode(r, (Flagged)));
	}
	function lPicked(Evil e) external returns (uint256) {
		(bool ok, bytes memory r) = address(e).call(abi.encodeCall(Evil.rPicked, ()));
		require(ok);
		return picked(abi.decode(r, (Picked)));
	}
	function lI8(Evil e) external returns (uint256) {
		(bool ok, bytes memory r) = address(e).call(abi.encodeCall(Evil.rI8, ()));
		require(ok);
		return signed(abi.decode(r, (int8)));
	}
	function lI128(Evil e) external returns (uint256) {
		(bool ok, bytes memory r) = address(e).call(abi.encodeCall(Evil.rI128, ()));
		require(ok);
		return signed(abi.decode(r, (int128)));
	}
	function lStrings(Evil e) external returns (uint256) {
		(bool ok, bytes memory r) = address(e).call(abi.encodeCall(Evil.rStrings, ()));
		require(ok);
		return strings(abi.decode(r, (string[])));
	}
	function lFlags(Evil e) external returns (uint256) {
		(bool ok, bytes memory r) = address(e).call(abi.encodeCall(Evil.rFlags, ()));
		require(ok);
		return flags(abi.decode(r, (Flag[])));
	}

	// A raw call never decodes its return data: a malformed reply still
	// succeeds and comes back as is; only abi.decode (the l* methods) rejects it.
	function rawBool(Evil e) external returns (uint256) {
		(bool ok, bytes memory r) = address(e).call(abi.encodeCall(Evil.rBool, ()));
		return (ok ? 1000 : 0) + r.length;
	}
	function rawBytes(Evil e) external returns (uint256) {
		(bool ok, bytes memory r) = address(e).call(abi.encodeCall(Evil.rBytes, ()));
		return (ok ? 1000 : 0) + r.length;
	}
	function rawPicked(Evil e) external returns (uint256) {
		(bool ok, bytes memory r) = address(e).call(abi.encodeCall(Evil.rPicked, ()));
		return (ok ? 1000 : 0) + r.length;
	}
	function rawI8(Evil e) external returns (uint256) {
		(bool ok, bytes memory r) = address(e).call(abi.encodeCall(Evil.rI8, ()));
		return (ok ? 1000 : 0) + r.length;
	}
	function rawStrings(Evil e) external returns (uint256) {
		(bool ok, bytes memory r) = address(e).call(abi.encodeCall(Evil.rStrings, ()));
		return (ok ? 1000 : 0) + r.length;
	}
}

struct Inner { bool a; uint8 n; bool b; bool c; }
struct Outer { Inner i; bool[3] fixedFlags; bool[] flags; Abc e; }

contract AbiEntryArgs {
	uint256 public made;

	constructor(bool f, Flagged memory g, Abc e) {
		made = (f ? 1 : 0) + (g.b ? 10 : 0) + uint256(g.x) * 100 + uint256(uint8(e)) * 100000;
	}

	function inner(Inner memory v) external pure returns (uint256) {
		return (v.a ? 1 : 0) + (v.b ? 10 : 0) + (v.c ? 100 : 0) + uint256(v.n) * 1000;
	}
	function outer(Outer memory v) external pure returns (uint256) {
		uint256 total = (v.i.a ? 1 : 0) + uint256(uint8(v.e)) * 10;
		for (uint256 k = 0; k < 3; ++k) if (v.fixedFlags[k]) total += 100 << k;
		return total + v.flags.length * 10000;
	}
	function grid(bool[3][] memory g) external pure returns (uint256) {
		uint256 total = g.length * 100;
		for (uint256 i = 0; i < g.length; ++i) if (g[i][0]) total += 1;
		return total;
	}
	function rows(Flagged[] memory r) external pure returns (uint256) {
		uint256 total = r.length * 1000;
		for (uint256 i = 0; i < r.length; ++i) total += (r[i].b ? 100 : 0) + r[i].x;
		return total;
	}
	function pair(bool a, uint8 n, Abc e) external pure returns (uint256) {
		return (a ? 1 : 0) + uint256(n) * 10 + uint256(uint8(e)) * 10000;
	}
}
