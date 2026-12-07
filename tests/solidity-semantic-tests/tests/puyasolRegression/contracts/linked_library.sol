// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// --link-library Liq: Pool's calls to Liq's public/external functions (pure
// and view included) run a delegate copy of the deployed Liq app (as solc
// DELEGATECALLs a linked library), against Pool's storage and msg context.
library Liq {
    struct Pos { uint256 debt; uint256 coll; address by; }
    struct Params { address user; uint256 amount; uint256 bonusBps; }
    event Liquidated(address indexed user, uint256 amount, uint256 seized, address by);

    function liquidate(mapping(address => Pos) storage positions, uint256[] storage history, Params memory params)
        external returns (uint256 left, uint256 seized)
    {
        Pos storage p = positions[params.user];
        require(p.debt >= params.amount, "too much");
        seized = bonus(params.amount, params.bonusBps);
        p.debt -= params.amount;
        p.coll -= seized;
        p.by = msg.sender;
        history.push(params.amount);
        emit Liquidated(params.user, params.amount, seized, msg.sender);
        return (p.debt, seized);
    }

    function addDebt(Pos storage p, uint256 amount) external { p.debt += amount; }

    struct Inner { uint256 v; }
    struct Outer { uint256 pad; Inner inner; }
    function bump(Inner storage i, uint256 k) external returns (uint256) { i.v += k; return i.v; }

    function bonus(uint256 amount, uint256 bps) public pure returns (uint256) { return amount + amount * bps / 10000; }

    function health(mapping(address => Pos) storage positions, address user) external view returns (uint256) {
        Pos storage p = positions[user];
        return p.debt == 0 ? type(uint256).max : p.coll * 100 / p.debt;
    }
}

contract Pool {
    mapping(address => Liq.Pos) internal positions;
    uint256[] internal history;
    uint256 public total;
    mapping(uint256 => Liq.Outer) internal outers;

    function open(address user, uint256 debt, uint256 coll) external {
        positions[user] = Liq.Pos(debt, coll, address(0));
        total += debt;
    }

    function liquidate(address user, uint256 amount) external returns (uint256 left, uint256 seized) {
        (left, seized) = Liq.liquidate({
            history: history,
            positions: positions,
            params: Liq.Params({user: user, amount: amount, bonusBps: 500})
        });
        total -= amount;
    }

    function addDebt(address user, uint256 amount) external { Liq.addDebt(positions[user], amount); }
    // A pointer one word into a mapping value; payable: solc's library has no callvalue check.
    function bump(uint256 id, uint256 k) external payable returns (uint256) { return Liq.bump(outers[id].inner, k); }
    function inner(uint256 id) external view returns (uint256) { return outers[id].inner.v; }
    function quote(uint256 amount) external pure returns (uint256) { return Liq.bonus(amount, 500); }
    function health(address user) external view returns (uint256) { return Liq.health(positions, user); }
    function get(address user) external view returns (uint256, uint256, address) {
        Liq.Pos storage p = positions[user];
        return (p.debt, p.coll, p.by);
    }
    function historyAt(uint256 i) external view returns (uint256, uint256) { return (history.length, history[i]); }
    function lib() external pure returns (address) { return address(Liq); }
}
