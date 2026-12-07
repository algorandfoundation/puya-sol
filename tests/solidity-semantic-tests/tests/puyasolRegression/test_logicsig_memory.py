"""A LogicSig runs its entry function's program, not its contract's approval program: the EVM memory the program uses
is initialized at the start of that program. The body allocates a `bytes` and reads the free memory pointer; the same
body as a contract function returns true on solc 0.8.38 and py-evm, under both of its code generators, so the LogicSig
approves a payment from its account. (The ABI profile gives the same LogicSig program.)"""
import os

from algosdk import transaction

from framework.dual import compile_source

SOURCE = """
    import {LogicSig} from "libs/AVM.sol";
    contract LogicSigMemory is LogicSig {
        function approve() public pure logicsig returns (bool) {
            bytes memory b = new bytes(1);
            b[0] = 0x01;
            uint256 p;
            assembly { p := mload(0x40) }
            return b[0] == 0x01 && p >= 0x80;
        }
    }
"""


def test_logicsig_initializes_the_memory_it_uses(harness, tmp_path, via_ir):
    result, _, output = compile_source(tmp_path, SOURCE, backend=True,
                                       extra=("--codegen", "via-ir" if via_ir else "legacy"))
    assert result.returncode == 0, result.stdout + result.stderr
    algod, funder = harness.localnet.algod, harness.localnet.account
    lsig = transaction.LogicSigAccount((output / "LogicSigMemory.bin").read_bytes())
    funding = transaction.PaymentTxn(funder.address, algod.suggested_params(), lsig.address(), 1_000_000,
                                     note=os.urandom(8))
    transaction.wait_for_confirmation(algod, algod.send_transaction(funding.sign(funder.private_key)), 4)
    payment = transaction.PaymentTxn(lsig.address(), algod.suggested_params(), funder.address, 1_000,
                                     note=os.urandom(8))
    transaction.wait_for_confirmation(
        algod, algod.send_transaction(transaction.LogicSigTransaction(payment, lsig)), 4)
