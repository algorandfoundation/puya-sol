// SPDX-License-Identifier: MIT
pragma solidity ^0.8.25;
contract YulValueLogs {
    function value() external payable returns (uint high, uint low, uint helper) {
        high = msg.value;
        assembly {
            function nested() -> r { r := add(callvalue(), 7) }
            low := callvalue()
            helper := nested()
        }
    }
    function payload(bytes memory data, uint topics, uint first) external {
        assembly {
            let p := add(data, 32)
            let n := mload(data)
            switch topics
            case 0 { log0(p, n) }
            case 1 { log1(p, n, first) }
            case 2 { log2(p, n, first, 2) }
            case 3 { log3(p, n, first, 2, 3) }
            case 4 { log4(p, n, first, 2, 3, 4) }
        }
    }
    function range(uint offset, uint length, uint topics) external returns (uint size) {
        assembly {
            switch topics
            case 0 { log0(offset, length) }
            case 1 { log1(offset, length, 1) }
            case 2 { log2(offset, length, 1, 2) }
            case 3 { log3(offset, length, 1, 2, 3) }
            case 4 { log4(offset, length, 1, 2, 3, 4) }
            size := msize()
        }
    }
    function order() external returns (uint sequence) {
        assembly {
            function mark(value, digit) -> result {
                mstore(0, add(mul(mload(0), 10), digit))
                result := value
            }
            log4(mark(not(0), 6), mark(0, 5), mark(11, 1), mark(22, 2), mark(33, 3), mark(44, 4))
            sequence := mload(0)
        }
    }
}
