// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// A CALL to this contract whose value exceeds the balance fails before
// the callee runs (typed: revert; low-level: (false, "") and empty return data).
contract SelfValueCheck {
    uint public got;
    receive() external payable {}
    function f() external payable { got = msg.value + 1; }
    function word() external pure returns (uint) { return 7; }

    function typed(uint extra) external returns (bool) {
        got = 0;
        this.f{value: address(this).balance + extra}();
        return got == address(this).balance + 1;
    }

    function viaPointer(uint extra) external returns (bool) {
        got = 0;
        function() external payable fp = this.f;
        fp{value: address(this).balance + extra}();
        return got == address(this).balance + 1;
    }

    /// (ok, returned length, callee ran, returndatasize after the call)
    function low(uint extra) external returns (bool ok, uint len, bool ran, uint rd) {
        got = 0;
        this.word(); // leaves 32 bytes of return data
        bytes memory r;
        (ok, r) = address(this).call{value: address(this).balance + extra}(abi.encodeCall(this.f, ()));
        len = r.length;
        ran = got != 0;
        assembly { rd := returndatasize() }
    }

    function lowBare(uint extra) external returns (bool ok, uint len, uint rd) {
        this.word();
        bytes memory r;
        (ok, r) = payable(address(this)).call{value: address(this).balance + extra}("");
        len = r.length;
        assembly { rd := returndatasize() }
    }

    function lowU64(uint64 extra) external returns (bool ok, bool ran) {
        got = 0;
        (ok,) = address(this).call{value: uint64(address(this).balance) + extra}(abi.encodeCall(this.f, ()));
        ran = got != 0;
    }

    /// Every spelling of the own balance reads the same (spendable) value.
    function spellings() external view returns (bool) {
        address s = address(this);
        uint y;
        uint z;
        assembly { y := balance(address()) z := selfbalance() }
        uint b = address(this).balance;
        return s.balance == b && y == b && z == b && b > 0;
    }

    function lowZero() external returns (bool ok, bool ran) {
        got = 0;
        (ok,) = address(this).call{value: 0}(abi.encodeCall(this.f, ()));
        ran = got != 0;
    }
}
