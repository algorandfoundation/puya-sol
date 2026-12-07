// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// USDC.e on Polygon (0x2791…4174: UChildERC20 behind a proxy) as the CTFExchange window uses it. OpenZeppelin 3.x
/// ERC20 semantics (transferFrom decrements even an unlimited allowance and emits Approval) and the implementation's
/// storage layout for the slots the window touches (balances 0, allowances 1, total supply 2, the blocklist 12 and the
/// pause flag 13), so mainnet's pre-window slots seed it unchanged. Names, roles and meta-transactions are not modelled.
contract USDCStandIn {
    mapping(address => uint256) private _balances;
    mapping(address => mapping(address => uint256)) private _allowances;
    uint256 private _totalSupply;
    uint256[9] private __unmodelled;      // slots 3..11
    mapping(address => uint256) private _blocked;
    bool private _paused;

    event Transfer(address indexed from, address indexed to, uint256 value);
    event Approval(address indexed owner, address indexed spender, uint256 value);

    function decimals() external pure returns (uint8) {
        return 6;
    }

    function totalSupply() external view returns (uint256) {
        return _totalSupply;
    }

    function balanceOf(address account) external view returns (uint256) {
        return _balances[account];
    }

    function allowance(address owner, address spender) external view returns (uint256) {
        return _allowances[owner][spender];
    }

    function approve(address spender, uint256 amount) external returns (bool) {
        _approve(msg.sender, spender, amount);
        return true;
    }

    function transfer(address recipient, uint256 amount) external returns (bool) {
        _transfer(msg.sender, recipient, amount);
        return true;
    }

    function transferFrom(address sender, address recipient, uint256 amount) external returns (bool) {
        _transfer(sender, recipient, amount);
        uint256 current = _allowances[sender][msg.sender];
        require(current >= amount, "ERC20: transfer amount exceeds allowance");
        _approve(sender, msg.sender, current - amount);
        return true;
    }

    function _transfer(address sender, address recipient, uint256 amount) internal {
        require(!_paused, "Pausable: paused");
        require(_blocked[sender] == 0 && _blocked[recipient] == 0, "Blocklistable: account is blocked");
        require(sender != address(0), "ERC20: transfer from the zero address");
        require(recipient != address(0), "ERC20: transfer to the zero address");
        uint256 balance = _balances[sender];
        require(balance >= amount, "ERC20: transfer amount exceeds balance");
        _balances[sender] = balance - amount;
        _balances[recipient] += amount;
        emit Transfer(sender, recipient, amount);
    }

    function _approve(address owner, address spender, uint256 amount) internal {
        require(owner != address(0), "ERC20: approve from the zero address");
        require(spender != address(0), "ERC20: approve to the zero address");
        _allowances[owner][spender] = amount;
        emit Approval(owner, spender, amount);
    }
}
