// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Structs holding internal function pointers have no ABI form, and solc asserts when asked whether one is
/// dynamically encoded ("Internal compiler error: Solidity assertion failed"). Two puya-sol paths asked: a memory
/// struct assigned into a member of another (unruggable-gateways' `vm.proofs = proofs`, OPVerifier) and inline
/// assembly in a function taking one (1inch FarmingLib's getData, PowerPod).
contract FunctionPointerStructs {
    struct Proofs {
        uint256 index;
        bytes order;
        function(uint256) internal pure returns (uint256) prove;
    }

    struct Machine {
        uint256 pos;
        Proofs proofs;
    }

    struct Info {
        function() internal view returns (uint256) getTotalSupply;
        bytes32 tag;
    }

    uint256 total;

    function double(uint256 x) internal pure returns (uint256) {
        return 2 * x;
    }

    function triple(uint256 x) internal pure returns (uint256) {
        return 3 * x;
    }

    function supply() internal view returns (uint256) {
        return total;
    }

    /// A struct with a function pointer assigned into a member: the member aliases it, as in solc.
    function run(uint256 x, bool useTriple) external pure returns (uint256, uint256, uint256) {
        Proofs memory proofs = Proofs(7, hex"010203", useTriple ? triple : double);
        Machine memory vm;
        vm.pos = 1;
        vm.proofs = proofs;
        proofs.index = 9;
        return (vm.proofs.prove(x), vm.proofs.index, vm.proofs.order.length);
    }

    /// Inline assembly in a function whose parameter is a struct with a function pointer.
    function shifted(Info memory self, uint256 x) internal view returns (uint256 r) {
        uint256 s = self.getTotalSupply();
        assembly {
            r := add(x, s)
        }
    }

    function setTotal(uint256 t) external {
        total = t;
    }

    function tagged(uint256 x) external view returns (uint256) {
        return shifted(Info(supply, bytes32(uint256(5))), x);
    }
}
