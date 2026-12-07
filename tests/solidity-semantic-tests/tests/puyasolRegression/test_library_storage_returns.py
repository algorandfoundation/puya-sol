"""A public library function returning a storage reference (`returns (uint256[] storage)`): solc's library ABI returns
its uint256 slot, as it passes storage parameters. The EVM entry route encoded it as the declared array, `.length`
of the slot word (puya: "ArrayLength.array: expression of WType biguint received"; the full-compilation bench's
SetLockable). Expected values are solc's: `self.tokens[who]` lives at keccak256(abi.encode(who, self))."""

from functools import partial

from Crypto.Hash import keccak
from eth_abi import encode

from framework.evm import evm_call
from framework.revert import Panic

EVM = ["--contract-abi", "evm", "--delegatable", "--delegate-calls"]
call = partial(evm_call, extra_fee=60_000, budget_pool=8)
TOKENS_OF = "tokensOf(Owned.Data storage,address)"  # solc's library signature names the storage type


def mapping_slot(key, slot):
    return int.from_bytes(keccak.new(digest_bits=256, data=encode(["address", "uint256"], [key, slot])).digest(), "big")


def test_library_storage_returns(harness):
    artifacts = harness.compile("puyasolRegression/contracts/library_storage_returns.sol",
                                extra_args=[*EVM, "--link-library", "Owned"])
    library = harness.deploy(artifacts, "Owned", fund_wei=20_000_000)
    for who in ("0x" + "11" * 20, "0x" + "22" * 20):
        for slot in (0, 1, 2**255 + 7):
            got = call(harness, library, TOKENS_OF, [slot, who], ("uint256",), types=["uint256", "address"])
            assert got == (mapping_slot(who, slot),), (who, slot)


def test_library_storage_return_bound_by_the_caller(harness):
    artifacts = harness.compile("puyasolRegression/contracts/library_storage_returns.sol",
                                extra_args=[*EVM, "--link-library", "Owned"])
    library = harness.deploy(artifacts, "Owned", fund_wei=20_000_000)
    registry = harness.deploy(artifacts, "Registry", fund_wei=20_000_000,
                              template_values={"TMPL_LIB_Owned": library.app_id})
    alice, bob = "0x" + "11" * 20, "0x" + "22" * 20
    for who, token in ((alice, 7), (alice, 9), (bob, 4)):
        call(harness, registry, "add(address,uint256)", [who, token], ())
    call(harness, registry, "pushVia(address,uint256)", [alice, 12], ())  # a write through the returned pointer
    assert call(harness, registry, "countOf(address)", [alice]) == (3,)
    assert call(harness, registry, "countOf(address)", [bob]) == (1,)
    assert call(harness, registry, "countOf(address)", ["0x" + "33" * 20]) == (0,)
    assert [call(harness, registry, "at(address,uint256)", [alice, i])[0] for i in range(3)] == [7, 9, 12]
    assert call(harness, registry, "at(address,uint256)", [bob, 0]) == (4,)
    call(harness, registry, "at(address,uint256)", [bob, 1], reverts=Panic(0x32))  # out of range: solc panics
