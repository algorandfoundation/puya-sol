// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

/// An outside contract of the CCIP replay (same code on both legs, at the contract's mainnet address): an integrator
/// whose call into CCIP is a root (an aggregator calling Router.ccipSend), the 1.6 ramps (their FeeQuoter / token
/// pool calls), or a message receiver.
/// - run: makes the root's calls in order, each with its value, and returns every call's outcome without reverting
///   (the root's outcome is what the legs compare).
/// - as a receiver: OffRamp's ERC-165 probe gets the interfaces the real receiver answered (setInterfaces), and the
///   delivery (ccipReceive, any message layout: the fallback) runs the CCIP calls the receiver made inside it, then
///   returns or reverts with the recorded data (program, set right before the root).
contract ReplayActor {
    struct Call {
        address target;
        uint256 value;
        uint256 gas;          // the gas the call had on mainnet (0: all that is left)
        bytes data;
    }

    mapping(bytes4 => bool) internal supported;
    mapping(bytes32 => bytes) internal answers;          // keccak256(calldata) -> what the real contract returned
    mapping(bytes32 => bool) internal answered;
    Call[] internal onReceive;
    bool internal receiveOk = true;
    bytes internal receiveRet;

    function setInterfaces(bytes4[] calldata ids) external {
        for (uint256 i = 0; i < ids.length; i++) {
            supported[ids[i]] = true;
        }
    }

    /// what the real contract answered to calls other than the delivery (OffRamp asks a receiver for its CCVs)
    function setAnswers(bytes[] calldata calls, bytes[] calldata rets) external {
        for (uint256 i = 0; i < calls.length; i++) {
            bytes32 k = keccak256(calls[i]);
            answers[k] = rets[i];
            answered[k] = true;
        }
    }

    /// the next delivery's behaviour
    function program(Call[] calldata calls, bool ok, bytes calldata ret) external {
        delete onReceive;
        for (uint256 i = 0; i < calls.length; i++) {
            onReceive.push(calls[i]);
        }
        receiveOk = ok;
        receiveRet = ret;
    }

    function run(Call[] calldata calls) external payable returns (bool[] memory oks, bytes[] memory rets) {
        oks = new bool[](calls.length);
        rets = new bytes[](calls.length);
        for (uint256 i = 0; i < calls.length; i++) {
            uint256 g = calls[i].gas == 0 ? gasleft() : calls[i].gas;
            (oks[i], rets[i]) = calls[i].target.call{value: calls[i].value, gas: g}(calls[i].data);
        }
    }

    function supportsInterface(bytes4 id) external view returns (bool) {
        return supported[id];
    }

    fallback() external payable {
        bytes32 k = keccak256(msg.data);
        if (answered[k]) {
            bytes memory a = answers[k];
            assembly {
                return(add(a, 32), mload(a))
            }
        }
        for (uint256 i = 0; i < onReceive.length; i++) {
            Call memory c = onReceive[i];
            uint256 g = c.gas == 0 ? gasleft() : c.gas;
            (bool ok, bytes memory ret) = c.target.call{value: c.value, gas: g}(c.data);
            ok; ret;
        }
        if (!receiveOk) {
            bytes memory r = receiveRet;
            assembly {
                revert(add(r, 32), mload(r))
            }
        }
    }

    receive() external payable {}
}
