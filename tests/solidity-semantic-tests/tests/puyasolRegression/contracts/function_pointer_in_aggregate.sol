// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A library function and a free function call an internal function pointer to a contract function that reaches
// them inside a struct, inside an array, or from storage.
library Readers {
    struct Info { function() internal view returns (uint256) get; uint256 scale; }
    struct Holder { function() internal view returns (uint256) get; }

    function read(Info memory info) internal view returns (uint256) { return info.get() * info.scale; }
    function readAll(function() internal view returns (uint256)[] memory getters) internal view returns (uint256 sum) {
        for (uint256 i = 0; i < getters.length; i++) sum = sum * 100 + getters[i]();
    }
    function readStored(Holder storage holder) internal view returns (uint256) { return holder.get() + 1000; }
}

function freeRead(Readers.Info memory info) view returns (uint256) { return info.get() + info.scale; }

contract FunctionPointerInAggregate {
    uint256 total = 7;
    Readers.Holder holder;

    function totalSupply() internal view returns (uint256) { return total; }
    function doubled() internal view returns (uint256) { return total * 2; }

    function setTotal(uint256 value) external { total = value; }
    function hold(bool second) external { holder.get = second ? doubled : totalSupply; }
    function throughStruct() external view returns (uint256) { return Readers.read(Readers.Info(totalSupply, 3)); }
    function throughArray() external view returns (uint256) {
        function() internal view returns (uint256)[] memory getters = new function() internal view returns (uint256)[](2);
        getters[0] = totalSupply;
        getters[1] = doubled;
        return Readers.readAll(getters);
    }
    function throughFree() external view returns (uint256) { return freeRead(Readers.Info(doubled, 5)); }
    function throughStorage() external view returns (uint256) { return Readers.readStored(holder); }
}
