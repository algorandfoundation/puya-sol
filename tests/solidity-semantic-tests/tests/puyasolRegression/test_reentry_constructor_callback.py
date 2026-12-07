"""--reentrant-calls: a constructor that calls back into the contract creating it, the Uniswap V3 deployer shape
(the creator stores the parameters, creates the child with `new`, and the child's constructor reads them from
msg.sender). `new` is a call-out of the creator like any call: the callbacks run in the creator's next frame, see what
the creator stored before `new`, and their writes are merged when the constructor returns. Expected values: solc
0.8.38 on py-evm."""

from functools import partial

from framework.evm import app_evm_address, evm_call, setup_frames

EVM = ["--contract-abi", "evm", "--delegatable", "--delegate-calls", "--reentrant-calls"]
call = partial(evm_call, extra_fee=600_000, budget_pool=15)


def test_a_constructor_calls_back_into_its_creator(harness):
    artifacts = harness.compile("puyasolRegression/contracts/evm/reentry_constructor_callback.sol", extra_args=EVM)
    deployer = harness.deploy(artifacts, "Deployer", fund_wei=20_000_000)
    setup_frames(harness, deployer)
    itself = app_evm_address(deployer.app_id)
    for count, (fee, spacing) in enumerate(((3000, 60), (500, -10)), start=1):
        (pool,) = call(harness, deployer, "deploy(uint24,int24)", [fee, spacing], ("address",))
        # the constructor read the parameters the creator stored just before `new`, and its index from register()
        assert call(harness, deployer, "poolState(address)", [pool], ("address", "uint24", "int24", "uint256")) == (
            itself, fee, spacing, count)
        # the creator sees what the constructor's callback wrote
        assert call(harness, deployer, "pools(uint24)", [fee], ("address",)) == (pool,)
        assert call(harness, deployer, "count()") == (count,)
        assert call(harness, deployer, "parameters()", (), ("address", "uint24", "int24")) == ("0x" + "00" * 20, 0, 0)
