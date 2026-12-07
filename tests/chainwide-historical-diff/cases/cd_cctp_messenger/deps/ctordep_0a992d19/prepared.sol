// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// CCTP MessageTransmitter stand-in.
///
/// TokenMessenger calls exactly three methods on it: sendMessage,
/// sendMessageWithCaller (both `returns (uint64)`) and replaceMessage (void).
///
/// It must NOT be the generic StubERC20: that stub answers any unknown
/// selector with its own ADDRESS in one word, and a 160-bit value fails
/// Solidity's `uint64` decode validation, which reverts with EMPTY data. That
/// swallowed 288 of 300 txns as `local-revert-but-hist-ok` — a green report on
/// 3% coverage. A real uint64 nonce is what the caller can actually decode.
///
/// The nonce is local and monotonic, not the historical one; it is identical on
/// both legs, so the differential verdict is untouched. Message accounting and
/// attestation are NOT modelled.
contract StubMessageTransmitter {
    uint64 public nextAvailableNonce;

    event MessageSent(bytes message);

    function sendMessage(uint32, bytes32, bytes calldata messageBody)
        external
        returns (uint64)
    {
        nextAvailableNonce += 1;
        emit MessageSent(messageBody);
        return nextAvailableNonce;
    }

    function sendMessageWithCaller(uint32, bytes32, bytes32, bytes calldata messageBody)
        external
        returns (uint64)
    {
        nextAvailableNonce += 1;
        emit MessageSent(messageBody);
        return nextAvailableNonce;
    }

    function replaceMessage(bytes calldata, bytes calldata, bytes calldata, bytes32)
        external
    {}

    // Anything else answers a ZERO word: it decodes cleanly as every numeric
    // width, which the address-answering stub does not.
    fallback() external payable {
        assembly {
            mstore(0x00, 0)
            return(0x00, 0x20)
        }
    }

    receive() external payable {}
}
