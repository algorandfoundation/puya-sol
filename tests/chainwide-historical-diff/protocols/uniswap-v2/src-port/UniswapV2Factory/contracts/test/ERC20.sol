pragma solidity >=0.8.0;
pragma abicoder v1;

import '../UniswapV2ERC20.sol';

contract ERC20 is UniswapV2ERC20 {
    constructor(uint _totalSupply) { unchecked {
        _mint(msg.sender, _totalSupply);
    }}
}
