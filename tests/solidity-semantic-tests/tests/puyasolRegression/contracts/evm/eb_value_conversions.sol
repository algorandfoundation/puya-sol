pragma solidity ^0.8.20;

// bytes20(address(...)) round trips (EVM profile only: no algorand-address form).
contract ValueConversions {
    function converted(bytes20 raw, uint160 n, bool b) external pure returns (bytes20, bytes20, bool) {
        return (bytes20(address(raw)), bytes20(address(n)), bool(b));
    }
}
