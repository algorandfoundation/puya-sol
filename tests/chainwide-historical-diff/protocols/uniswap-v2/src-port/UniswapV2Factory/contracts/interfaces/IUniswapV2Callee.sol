pragma solidity >=0.8.0;
pragma abicoder v1;

interface IUniswapV2Callee {
    function uniswapV2Call(address sender, uint amount0, uint amount1, bytes calldata data) external;
}
