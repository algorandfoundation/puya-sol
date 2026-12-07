// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// The Uniswap V3 deployer shape: the creator stores the parameters, creates the child with `new`, and the child's
// constructor calls back into its creator (msg.sender) to read them. A second callback writes the creator's storage.
interface IDeployer {
    function parameters() external view returns (address factory, uint24 fee, int24 tickSpacing);
    function register(uint24 fee) external returns (uint256);
}

contract Pool {
    address public factory;
    uint24 public fee;
    int24 public tickSpacing;
    uint256 public index;

    constructor() {
        (factory, fee, tickSpacing) = IDeployer(msg.sender).parameters();
        index = IDeployer(msg.sender).register(fee);
    }
}

contract Deployer is IDeployer {
    struct Parameters {
        address factory;
        uint24 fee;
        int24 tickSpacing;
    }

    Parameters public override parameters;
    mapping(uint24 => address) public pools;
    uint256 public count;

    function register(uint24 fee_) external override returns (uint256) {
        pools[fee_] = msg.sender;
        return ++count;
    }

    function deploy(uint24 fee_, int24 spacing) external returns (address pool) {
        parameters = Parameters({factory: address(this), fee: fee_, tickSpacing: spacing});
        pool = address(new Pool());
        delete parameters;
        require(pools[fee_] == pool, "the constructor's write is missing");
    }

    function poolState(address pool) external view returns (address, uint24, int24, uint256) {
        Pool p = Pool(pool);
        return (p.factory(), p.fee(), p.tickSpacing(), p.index());
    }
}
