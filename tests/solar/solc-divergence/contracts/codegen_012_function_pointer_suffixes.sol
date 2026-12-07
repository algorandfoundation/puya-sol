// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Solar CODEGEN-012: solc keeps an external function pointer in assembly as two raw words, so dirty values
// assigned to `.address` and `.selector` read back unchanged in assembly; Solidity-level reads are cleaned.
contract FunctionPointerSuffixes {
    function target() external pure returns (uint256) { return 1; }

    function rawInAssembly() external view returns (uint256 a, uint256 s) {
        function() external pure returns (uint256) f = this.target;
        assembly {
            f.address := not(0)
            f.selector := not(0)
            a := f.address
            s := f.selector
        }
    }

    function cleanInSolidity() external view returns (address a, bytes4 s) {
        function() external pure returns (uint256) f = this.target;
        assembly {
            f.address := not(0)
            f.selector := not(0)
        }
        a = f.address;
        s = f.selector;
    }

    function rawSelectorInAssembly() external view returns (uint256 s) {
        function() external pure returns (uint256) f = this.target;
        assembly {
            f.selector := not(0)
            s := f.selector
        }
    }

    function cleanRoundTrip() external view returns (bool sameAddress, bool sameSelector) {
        function() external pure returns (uint256) f = this.target;
        address before = f.address;
        bytes4 selector = f.selector;
        assembly {
            f.address := f.address
            f.selector := f.selector
        }
        sameAddress = f.address == before;
        sameSelector = f.selector == selector;
    }
}
