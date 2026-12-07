"""NatSpec reaches ARC-56 from the tags solc parses: @notice and @dev make a method's description (with @title, the
contract's), @param each argument's and @return the result's; @custom tags stay out, and an override without a
comment takes its base's, as solc copies the tags. A public variable's comment describes its getter."""
import json

SOURCE = """// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

abstract contract Base {
    /// @notice Answers 1.
    /// @return The answer.
    function ping() external pure virtual returns (uint64);
}

/// @title Vault
/// @notice Holds deposits.
/// @dev Escrow-backed.
/// @custom:security-contact nobody
contract Vault is Base {
    /// @notice The total deposited.
    uint256 public total;

    /// @notice Deposits `amount`.
    /// @dev Adds to the total.
    /// @param amount The amount to add.
    /// @param note A note, unused.
    /// @return newTotal The total after the deposit.
    function deposit(uint64 amount, bytes calldata note) external returns (uint256 newTotal) {
        note;
        total += amount;
        return total;
    }

    /// @custom:internal yes
    function plain() external {}

    function ping() external pure override returns (uint64) { return 1; }
}
"""


def test_natspec_tags_describe_the_contract_its_methods_and_their_arguments(harness, tmp_path):
    source = tmp_path / "Vault.sol"
    source.write_text(SOURCE)
    spec = json.loads(harness.compile(source).by_contract["Vault"]["arc56"].read_text())
    assert spec["desc"] == "Vault\nHolds deposits.\nEscrow-backed."
    methods = {method["name"]: method for method in spec["methods"]}
    deposit = methods["deposit"]
    assert deposit["desc"] == "Deposits `amount`.\nAdds to the total."
    assert {arg["name"]: arg.get("desc") for arg in deposit["args"]} == {
        "amount": "The amount to add.", "note": "A note, unused."}
    assert deposit["returns"]["desc"] == "newTotal The total after the deposit."
    assert methods["plain"].get("desc") is None
    assert methods["ping"]["desc"] == "Answers 1." and methods["ping"]["returns"]["desc"] == "The answer."
    assert methods["total"]["desc"] == "The total deposited."
