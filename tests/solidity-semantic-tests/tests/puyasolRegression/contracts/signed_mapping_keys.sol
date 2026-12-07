// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

type Tick is int24;

/// A signed key computed by arithmetic names the same entry as the same key
/// passed as a parameter (Uniswap's `ticks[tickNext]` shape).
contract SignedKeys {
    mapping(int24 => uint256) public liq;
    mapping(Tick => uint256) public tickLiq;
    mapping(int8 => uint256) public small;

    function add(int24 tick, uint256 v) external { liq[tick] += v; }
    function addTick(int24 tick, uint256 v) external { tickLiq[Tick.wrap(tick)] += v; }
    function addSmall(int8 key, uint256 v) external { small[key] += v; }

    function crossNext(int24 tick, int24 spacing) external view returns (uint256) {
        int24 next = (tick / spacing - 1) * spacing;
        return liq[next];
    }
    function viaSub(int24 a, int24 b) external view returns (uint256) { return liq[a - b]; }
    function viaUnchecked(int24 a, int24 b) external view returns (uint256) { unchecked { return liq[a - b]; } }
    function viaCompound(int24 a, int24 b) external view returns (uint256) { int24 t = a; t -= b; return liq[t]; }
    function viaIncrement(int24 a) external view returns (uint256) { int24 t = a; t++; return liq[t]; }
    function viaMemory(int24 a) external view returns (uint256) {
        int24[] memory xs = new int24[](1);
        xs[0] = a - 1;
        return liq[xs[0]];
    }
    function viaLiteral() external view returns (uint256) { return liq[-120]; }
    function writeComputed(int24 tick, int24 spacing, uint256 v) external { liq[(tick / spacing - 1) * spacing] += v; }
    function viaTick(int24 a) external view returns (uint256) { return tickLiq[Tick.wrap(a - 1)]; }
    function viaSmall(int8 a) external view returns (uint256) { return small[a * 2]; }
}
