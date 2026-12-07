// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract Vault {
    address public owner;
    uint256 public total;
    mapping(address => uint256) public bal;
    event Deposited(address indexed who, uint256 amount, uint256 total);

    constructor(address o) { owner = o; }

    function deposit(address who, uint256 amount) external {
        require(msg.sender == owner, "not owner");
        require(amount > 0, "zero");
        bal[who] += amount;
        total += amount;
        emit Deposited(who, amount, total);
    }
}

contract VaultFactory {
    Vault public first;
    Vault[] public vaults;
    mapping(address => Vault) public vaultOf;
    uint256 public created;
    event Created(address indexed vault, address indexed who, uint256 index);
    event Routed(address indexed vault, address who, uint256 amount);

    constructor() {
        first = new Vault(address(this));
        vaults.push(first);
        created = 1;
    }

    function create(address who) external returns (address) {
        Vault v = new Vault(address(this));
        vaults.push(v);
        vaultOf[who] = v;
        created += 1;
        emit Created(address(v), who, vaults.length - 1);
        return address(v);
    }

    function deposit(uint256 index, address who, uint256 amount) external {
        Vault v = vaults[index];
        v.deposit(who, amount);
        emit Routed(address(v), who, amount);
    }

    function totalOf(uint256 index) external view returns (uint256) { return vaults[index].total(); }
    function balanceIn(uint256 index, address who) external view returns (uint256) { return vaults[index].bal(who); }
    function ownerOf(uint256 index) external view returns (address) { return vaults[index].owner(); }
    function count() public view returns (uint256) { return vaults.length; }
    function countViaThis() external view returns (uint256) { return this.count(); }
}
