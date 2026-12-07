// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

/// A replay stand-in for every token of the CCIP phase-1 window (the phase-1 pools' tokens, LINK and WETH
/// included; same code on both legs, as uniswap-v3-chaindiff/standins/StandInERC20.sol). Every holder starts with
/// INITIAL tokens: token transactions outside CCIP are not replayed, so mainnet holders' inflows (swaps, transfers)
/// are not either; balances move from there. transferFrom checks no allowance (approvals are token transactions
/// too); approve still records and logs. decimals is the real token's. mint / burn / burnFrom for the BurnMint pools
/// (no roles: only the pools call them). deposit / withdraw for WETH: the Router wraps a native fee; NATIVE_SCALE is
/// how many wei one unit of the leg's native value is (1 on the EVM leg, 10^12 on the AVM leg, whose microAlgo
/// payments carry mainnet wei / 10^12: chainwide/native.py "round").
contract StandInToken {
    event Transfer(address indexed from, address indexed to, uint256 value);
    event Approval(address indexed owner, address indexed spender, uint256 value);
    event Deposit(address indexed dst, uint256 wad);
    event Withdrawal(address indexed src, uint256 wad);

    uint256 public constant INITIAL = 2 ** 128;
    uint256 internal constant NATIVE_SCALE = 1;          // build.py sets 10**12 for the AVM leg's build
    uint8 public immutable decimals;
    uint256 public constant totalSupply = 2 ** 200;      // not tracked: a mint / burn costs no extra storage write
    mapping(address => int256) internal moved;
    mapping(address => mapping(address => uint256)) public allowance;

    constructor(uint8 decimals_) {
        decimals = decimals_;
    }

    function balanceOf(address holder) public view returns (uint256) {
        return uint256(int256(INITIAL) + moved[holder]);
    }

    function approve(address spender, uint256 amount) external returns (bool) {
        allowance[msg.sender][spender] = amount;
        emit Approval(msg.sender, spender, amount);
        return true;
    }

    function transfer(address to, uint256 amount) external returns (bool) {
        _move(msg.sender, to, amount);
        return true;
    }

    function transferFrom(address from, address to, uint256 amount) external returns (bool) {
        _move(from, to, amount);
        return true;
    }

    function mint(address account, uint256 amount) external {
        moved[account] += int256(amount);
        emit Transfer(address(0), account, amount);
    }

    function burn(uint256 amount) external {
        _burn(msg.sender, amount);
    }

    function burn(address account, uint256 amount) external {
        _burn(account, amount);
    }

    function burnFrom(address account, uint256 amount) external {
        _burn(account, amount);
    }

    function deposit() external payable {
        uint256 wad = msg.value * NATIVE_SCALE;
        moved[msg.sender] += int256(wad);
        emit Deposit(msg.sender, wad);
    }

    function withdraw(uint256 wad) external {
        require(balanceOf(msg.sender) >= wad, "StandInToken: balance");
        moved[msg.sender] -= int256(wad);
        emit Withdrawal(msg.sender, wad);
        (bool ok,) = msg.sender.call{value: wad / NATIVE_SCALE}("");
        require(ok, "StandInToken: native");
    }

    function _burn(address account, uint256 amount) internal {
        require(balanceOf(account) >= amount, "StandInToken: balance");
        moved[account] -= int256(amount);
        emit Transfer(account, address(0), amount);
    }

    function _move(address from, address to, uint256 amount) internal {
        require(balanceOf(from) >= amount, "StandInToken: balance");
        moved[from] -= int256(amount);
        moved[to] += int256(amount);
        emit Transfer(from, to, amount);
    }
}
