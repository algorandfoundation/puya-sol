"""`.balance` of a contract address held in an `address` reads the contract's balance.

A contract value is bzero24 ++ appId. `address(c).balance` resolved it to the application's
escrow, but `a.balance` after `address a = address(c)` read the literal bytes, an account
nobody funds, and returned 0. Solidity (legacy and via-IR 0.8.34) gives one value for all
three reads.
"""
from framework import as_int

SOURCE = "puyasolRegression/contracts/balance_stored_address.sol"


def test_balance_of_stored_contract_address(harness):
    app = harness.compile_and_deploy(SOURCE, "BalanceStoredAddress", fund_wei=8_000_000)
    cast, stored, param = map(as_int, harness.call(app, "probe()", extra_fee=30_000).abi_return)
    assert cast > 0
    assert (stored, param) == (cast, cast)
