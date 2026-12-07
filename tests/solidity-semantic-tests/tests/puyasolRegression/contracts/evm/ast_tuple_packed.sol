pragma solidity ^0.8.20;

// Tuple assignment of packed struct members (an address beside a uint16: EVM profile only).
contract AstTuplePacked {
    struct Packed { address account; uint16 tag; }
    Packed private px;
    Packed private py;

    function packedMembers() external returns (bool) {
        px = Packed(msg.sender, 11);
        py = Packed(address(this), 22);
        (px, py) = (py, px);
        return px.account == msg.sender && py.account == msg.sender && px.tag == 11 && py.tag == 11;
    }
}
