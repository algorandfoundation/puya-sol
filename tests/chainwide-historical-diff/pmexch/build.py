#!/usr/bin/env python3
"""build.py : the replay port (prepare) and both legs' programs.

  python3 build.py prepare                    # OUT/src/: the exchange, CTF and stand-in sources of the replay port
  python3 build.py avm                        # puya-sol (PUYA_SOL_COMPILER, else build/puya-sol) -> OUT/avm/<Name>/
  <evm venv python> build.py evm              # solc 0.8.39 (chd_common.ORACLE_SOLC) via solcx -> OUT/evm/<Name>.json (abi, bytecode)

Sources: the exchange as verified (cases/cd_pm_ctfexchange/src, 0x4bfb…982e, the build that fits the AVM program
cap), the CTF's 0.8 port (cases/cd_pm_ctf/prepared.sol, pmctf's program) and standins/USDCStandIn.sol. The replay
port keeps mainnet's hashes of contract identities (common.py); every edit is a whole-expression replacement checked
to apply exactly once:

  EIP712._buildDomainSeparator   block.chainid, address(this)      -> 137, the mainnet exchange
  PolyFactoryHelper              the factories' getImplementation() / masterCopy() answers -> constants (fixture)
  CTHelpers.getPositionId        the collateral stand-in's identity -> USDC.e's mainnet address
  Assets constructor             IERC20(collateral).approve(ctf, max) dropped: the allowance it sets is seeded from
                                 mainnet like all state, and on the AVM a --reentrant-calls program cannot call out
                                 before its re-entry frames exist (they are set up after construction)

AVM flags: the EVM ABI, the verified pipeline (legacy codegen), chain id 137, the chaindiff corpus's research
divergences (solmate's SafeTransferLib: low-level call outcome, gasleft), and the re-entry family: the CTF calls the exchange
back (onERC1155Received) while the exchange is calling it, so the exchange is --delegatable --reentrant-calls (its
re-entry frames answer the callback) and the CTF and the stand-in --reentrant-calls (calls into an app that is
calling out are routed to its frame). EVM: solc 0.8.39, the exchange at its verified settings (1,000,000 runs,
london), the CTF and the stand-in as pmctf (200 runs, petersburg).
"""
from __future__ import annotations

import json
import pathlib
import shutil
import sys

HERE = pathlib.Path(__file__).resolve().parent
LANE = HERE.parent
sys.path.insert(0, str(HERE))
sys.path.append(str(LANE))
import common as C  # noqa: E402
import lanes  # noqa: E402

EXCHANGE_CASE = LANE / "cases" / "cd_pm_ctfexchange"
CTF_SOURCE = LANE / "cases" / "cd_pm_ctf" / "prepared.sol"
STANDIN = HERE / "standins" / "USDCStandIn.sol"
SRC = C.OUT / "src"
EXCHANGE_ROOT = SRC / "exchange"
EXCHANGE_MAIN = "src/exchange/CTFExchange.sol"
REMAPPINGS = json.loads((EXCHANGE_CASE / "case.json").read_text())["multifile"]["remappings"]
REENTRY = ["--reentrant-calls"]
AVM_FLAGS = ["--contract-abi", "evm", "--codegen", "legacy", "--evm-chain-id", "137"]


def research_flags() -> list[str]:
    """the research divergences every chaindiff build passes (tests/sizes/sizes.py RESEARCH_FLAGS)"""
    sys.path.insert(0, str(LANE.parents[1] / "tests" / "sizes"))
    import sizes
    return list(sizes.RESEARCH_FLAGS)


def checksum(address: str) -> str:
    from eth_utils import to_checksum_address
    return to_checksum_address(address)


def word_address(word: str) -> str:
    return "0x" + word[-40:]


def patch(path: pathlib.Path, old: str, new: str) -> None:
    text = path.read_text()
    if text.count(old) != 1:
        raise SystemExit(f"{path}: expected exactly one {old!r}")
    path.write_text(text.replace(old, new))


def prepare() -> None:
    consts = C.load_state()["consts"]
    if SRC.exists():
        shutil.rmtree(SRC)
    shutil.copytree(EXCHANGE_CASE / "src", EXCHANGE_ROOT)
    patch(EXCHANGE_ROOT / "lib/openzeppelin-contracts/contracts/utils/cryptography/EIP712.sol",
          "keccak256(abi.encode(typeHash, nameHash, versionHash, block.chainid, address(this)))",
          f"keccak256(abi.encode(typeHash, nameHash, versionHash, uint256(137), address({checksum(C.EXCHANGE)})))")
    patch(EXCHANGE_ROOT / "src/exchange/mixins/Assets.sol", "IERC20(collateral).approve(ctf, type(uint256).max);",
          "// approve(ctf, max): seeded from mainnet")
    helper = EXCHANGE_ROOT / "src/exchange/mixins/PolyFactoryHelper.sol"
    patch(helper, "return IPolyProxyFactory(proxyFactory).getImplementation();",
          f"return {checksum(word_address(consts['proxy_implementation']))};")
    patch(helper, "return IPolySafeFactory(safeFactory).masterCopy();",
          f"return {checksum(word_address(consts['safe_master_copy']))};")
    (SRC / "ctf").mkdir(parents=True)
    ctf = SRC / "ctf" / "ConditionalTokens.sol"
    shutil.copy(CTF_SOURCE, ctf)
    stand_in = checksum("0x" + C.app_identity(C.USDC_APP).hex())
    patch(ctf, "return uint(keccak256(abi.encodePacked(collateralToken, collectionId)));",
          f"return uint(keccak256(abi.encodePacked(address(collateralToken) == {stand_in} ? "
          f"{checksum(C.USDC)} : address(collateralToken), collectionId)));")
    (SRC / "standin").mkdir(parents=True)
    shutil.copy(STANDIN, SRC / "standin" / STANDIN.name)
    print(f"prepared {SRC}")


def units():
    """name -> (avm args, evm (unit, sources, settings, kwargs))"""
    def tree(root: pathlib.Path):
        return {str(p.relative_to(root)): {"content": p.read_text()} for p in root.rglob("*.sol")}
    ex = (["--source", str(EXCHANGE_ROOT / EXCHANGE_MAIN), "--import-path", str(EXCHANGE_ROOT),
           *[x for r in REMAPPINGS for x in ("--remapping", r)], *AVM_FLAGS, "--delegatable", "--delegate-calls", *REENTRY],
          (EXCHANGE_MAIN, tree(EXCHANGE_ROOT), {"optimizer": {"enabled": True, "runs": 1_000_000}, "evmVersion": "london",
                                                 "remappings": REMAPPINGS},
           {"allow_paths": [str(EXCHANGE_ROOT)], "base_path": str(EXCHANGE_ROOT)}))
    small = {"optimizer": {"enabled": True, "runs": 200}, "evmVersion": "petersburg"}
    out = {"CTFExchange": ex}
    for name, path in (("ConditionalTokens", SRC / "ctf" / "ConditionalTokens.sol"),
                       ("USDCStandIn", SRC / "standin" / STANDIN.name)):
        out[name] = (["--source", str(path), "--import-path", str(path.parent), *AVM_FLAGS, *REENTRY],
                     (path.name, {path.name: {"content": path.read_text()}}, small, {}))
    return out


def build_avm() -> None:
    lanes.build_avm(C.OUT, ((name, [*avm, *research_flags()]) for name, (avm, _evm) in units().items()))


def build_evm() -> None:
    lanes.build_evm(C.OUT, ((name, *evm) for name, (_avm, evm) in units().items()))


if __name__ == "__main__":
    {"prepare": prepare, "avm": build_avm, "evm": build_evm}[sys.argv[1]]()
