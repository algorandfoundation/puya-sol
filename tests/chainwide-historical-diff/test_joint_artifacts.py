"""Joint EVM-profile/slot artifacts must never alias per-contract replay output."""
import json

import pytest

import oracle_cctp_historical as historical
import refresh_cctp_artifacts as refresh


def artifact(directory, contract="Example", *, methods=None, named=False, event="JointEvent",
             teal="int 1", lifecycle=None):
    directory.mkdir(parents=True, exist_ok=True)
    spec = {
        "methods": methods if methods is not None else [],
        "state": {"keys": {"global": {"counter": {}}}} if named else {},
        "events": [{"name": event, "args": []}],
    }
    for suffix in historical.ARTIFACT_SUFFIXES:
        path = directory / f"{contract}.{suffix}"
        if suffix == "arc56.json":
            path.write_text(json.dumps(spec))
        elif suffix.endswith(".bin"):
            path.write_bytes(b"\x01")
        else:
            path.write_text(f"// {event}\n{teal}\n")
    if lifecycle is not None:
        (directory / "artifact-manifest.json").write_text(json.dumps({"lifecycle": {contract: lifecycle}}))
    return spec


def test_missing_joint_directory_never_falls_back_to_legacy(tmp_path):
    artifact(tmp_path / "sample/out_avm")
    with pytest.raises(historical.ArtifactError, match="out_avm_joint.*missing.*refresh_cctp"):
        historical.check_joint_artifact(tmp_path, "sample", "Example")


def test_joint_readers_ignore_conflicting_per_contract_output(tmp_path):
    artifact(tmp_path / "sample/out_avm", methods=[{"name": "__postInit"}], event="Legacy")
    directory = tmp_path / "sample" / historical.JOINT_ARTIFACT_DIR
    expected = artifact(directory)
    checked = historical.check_joint_artifact(tmp_path, "sample", "Example")
    assert checked["artifact"] == str(directory / "Example.arc56.json")
    assert "JointEvent" in historical.read_artifact(directory, "Example")["source"]


@pytest.mark.parametrize("bad_profile", ["arc4-abi", "named-storage"])
def test_joint_validator_rejects_wrong_profiles(tmp_path, bad_profile):
    artifact(tmp_path / "sample" / historical.JOINT_ARTIFACT_DIR,
             methods=[{"name": "read", "args": []}] if bad_profile == "arc4-abi" else None,
             named=bad_profile == "named-storage")
    with pytest.raises(historical.ArtifactError):
        historical.check_joint_artifact(tmp_path, "sample", "Example")


def test_joint_validator_checks_selectors_and_postinit_arity(tmp_path):
    """Every replayed signature is routed (its keccak selector is in the program);
    the deferred constructor's lifecycle route takes the constructor's arity."""
    selector = historical.evm_selector("pause()").hex()
    directory = tmp_path / "sample" / historical.JOINT_ARTIFACT_DIR
    artifact(directory, teal=f"pushbytes 0x{selector}",
             lifecycle={"__postInit": {"selector": "0x00000000", "signature": "__postInit(address,uint32)"}})
    checked = historical.check_joint_artifact(tmp_path, "sample", "Example", signatures=["pause()"],
                                              postinit_arity=2)
    assert checked["signatures_checked"] == 2
    with pytest.raises(historical.ArtifactError, match="unpause"):
        historical.check_joint_artifact(tmp_path, "sample", "Example", signatures=["unpause()"])
    with pytest.raises(historical.ArtifactError, match="__postInit takes 2"):
        historical.check_joint_artifact(tmp_path, "sample", "Example", postinit_arity=3)


def test_a_creation_program_is_checked_against_its_runtime_program(tmp_path):
    """--creation-runtime-separation: the creation program routes no interface function; the replay's calls reach
    the runtime program its `__postInit` (an UpdateApplication) installs, so the selectors are looked up there, and
    a missing runtime program is reported. read_artifact carries the runtime program the deployment installs."""
    selector = historical.evm_selector("pause()").hex()
    directory = tmp_path / "sample" / historical.JOINT_ARTIFACT_DIR
    route = {"selector": "0x00000000", "signature": "__postInit()", "completion": "UpdateApplication"}
    artifact(directory, lifecycle={"__postInit": route})
    with pytest.raises(historical.ArtifactError, match="Example__runtime"):
        historical.check_joint_artifact(tmp_path, "sample", "Example", signatures=["pause()"])
    for suffix in historical.ARTIFACT_SUFFIXES[:4]:
        path = directory / f"Example__runtime.{suffix}"
        if suffix.endswith(".bin"):
            path.write_bytes(b"\x02")
        else:
            path.write_text(f"pushbytes 0x{selector}\n")
    checked = historical.check_joint_artifact(tmp_path, "sample", "Example", signatures=["pause()"])
    assert checked["signatures_checked"] == 1
    runtime = historical.read_artifact(directory, "Example")["runtime"]
    assert selector in runtime["source"] and runtime["approval_program"] == b"\x02"
    assert selector in historical.installed_program(historical.read_artifact(directory, "Example"))["source"]


@pytest.mark.parametrize("extra_state", [None, "owner", "local-map", "box-key"])
def test_joint_validator_allows_only_cctp_immutable_globals(tmp_path, extra_state):
    directory = tmp_path / "sample" / historical.JOINT_ARTIFACT_DIR
    spec = artifact(directory, "MessageTransmitterV2")
    spec["state"] = {"keys": {"global": {"localDomain": {}, "version": {}}}}
    if extra_state == "owner":
        spec["state"]["keys"]["global"]["owner"] = {}
    elif extra_state == "local-map":
        spec["state"]["maps"] = {"local": {"localDomain": {}}}
    elif extra_state == "box-key":
        spec["state"]["keys"]["box"] = {"version": {}}
    (directory / "MessageTransmitterV2.arc56.json").write_text(json.dumps(spec))
    if extra_state:
        with pytest.raises(historical.ArtifactError, match="compiled WITHOUT"):
            historical.check_joint_artifact(tmp_path, "sample", "MessageTransmitterV2")
    else:
        assert historical.check_joint_artifact(
            tmp_path, "sample", "MessageTransmitterV2"
        )["storage_model"] == "evm-slots"


def test_history_loading_does_not_require_compiled_artifacts(tmp_path, monkeypatch):
    monkeypatch.setattr(historical, "CASE_CONFIG", {"sample": {"contract": "Example"}})
    directory = tmp_path / "sample"
    directory.mkdir()
    for name in ("case", "calls", "registry"):
        (directory / f"{name}.json").write_text("{}")
    assert historical.CaseData.load(tmp_path, "sample").case == {}


def test_refresh_writes_only_joint_output(tmp_path, monkeypatch):
    directory = tmp_path / "cctp_transmitter"
    directory.mkdir()
    (directory / "case.json").write_text("{}")
    (directory / "prepared.sol").write_text("contract C {}")
    old = directory / "out_avm"
    artifact(old, event="Untouched")
    compiled = []
    monkeypatch.setattr(refresh, "compile_into", lambda out, source, label, *extra: compiled.append(out))
    refresh.refresh("cctp_transmitter", tmp_path, {"STUB_SOURCE": {"tag": "cctp_minter"}})
    assert compiled == [directory / historical.JOINT_ARTIFACT_DIR]
    assert "Untouched" in (old / "Example.approval.teal").read_text()
    assert refresh.JOINT_LANE_ARGS[:2] == ["--contract-abi", "evm"]
    assert "--xchain-template" in refresh.JOINT_LANE_ARGS


def test_joint_event_reader_uses_joint_arc56(tmp_path, monkeypatch):
    import cctp_joint_diff

    monkeypatch.setattr(cctp_joint_diff, "CASE_CONFIG", {"sample": {"contract": "Example"}})
    monkeypatch.setattr(cctp_joint_diff, "UPGRADES", [])
    artifact(tmp_path / "sample/out_avm", event="Legacy")
    artifact(tmp_path / "sample" / historical.JOINT_ARTIFACT_DIR)
    assert [name for name, _ in cctp_joint_diff.arc56_event_index(tmp_path).values()] == ["JointEvent"]


def test_empty_events_are_compared_even_when_arc56_omits_them(tmp_path, monkeypatch):
    import cctp_joint_diff as diff

    monkeypatch.setattr(diff, "CASE_CONFIG", {})
    monkeypatch.setattr(diff, "UPGRADES", [])
    index = diff.arc56_event_index(tmp_path, {"CCTP": [
        {"type": "event", "name": "Pause", "inputs": []},
        {"type": "event", "name": "Unpause", "inputs": []},
    ]})
    assert diff.decode_avm_log("cf23a30f", index) == ("Pause", ())
    assert diff.decode_avm_log("b163ee0b", index) == ("Unpause", ())
    assert diff.decode_avm_log("cf23a30f00", index) is None


def test_evm_profile_events_come_from_the_verified_abi(tmp_path, monkeypatch):
    """The EVM profile's ARC-56 lists no events: the ABI gives each one its ARC-28 shape."""
    import hashlib

    import cctp_joint_diff as diff

    monkeypatch.setattr(diff, "CASE_CONFIG", {})
    monkeypatch.setattr(diff, "UPGRADES", [])
    index = diff.arc56_event_index(tmp_path, {"CCTP": [
        {"type": "event", "name": "MessageSent", "inputs": [{"name": "message", "type": "bytes"}]},
        {"type": "event", "name": "Anon", "anonymous": True, "inputs": []},
    ]})
    selector = hashlib.new("sha512_256", b"MessageSent(byte[])").digest()[:4]
    assert index[selector][0] == "MessageSent"
    assert [name for name, _ in index.values()] == ["MessageSent"]


def test_evm_events_logs_decode_like_the_evm_leg(tmp_path, monkeypatch):
    """`--events evm`: topic0 ++ indexed topics ++ ABI data, in one AVM log."""
    from eth_abi import encode

    import cctp_joint_diff as diff
    import lanes
    from event_diff import decode_avm_log_bytes

    monkeypatch.setattr(diff, "CASE_CONFIG", {})
    monkeypatch.setattr(diff, "UPGRADES", [])
    event = {"type": "event", "name": "Burn", "inputs": [
        {"name": "who", "type": "address", "indexed": True},
        {"name": "tag", "type": "bytes", "indexed": True},
        {"name": "amount", "type": "uint256", "indexed": False},
        {"name": "memo", "type": "bytes", "indexed": False}]}
    abis = {"CCTP": [event]}
    who = bytes(24) + (1234).to_bytes(8, "big")           # an app's 32-byte address word
    tag = bytes(range(32))
    log = (diff.keccak(b"Burn(address,bytes,uint256,bytes)") + who + tag
           + encode(["uint256", "bytes"], [7, b"\x01\x02"]))
    topics = diff.solc_event_index(abis)
    assert diff.decode_avm_log(log.hex(), diff.arc56_event_index(tmp_path, abis), topics) == (
        "Burn", ("0x" + who[12:].hex(), "indexed-dynamic:" + tag.hex(), 7, "0x0102"))
    assert diff.decode_avm_log((log + b"\x00").hex(), {}, topics) is None
    got = decode_avm_log_bytes([log], [event])
    assert [(g["name"], g["args"]) for g in got] == [("Burn", [who, tag, 7, b"\x01\x02"])]
    table = {(diff.keccak(b"Burn(address,bytes,uint256,bytes)").hex(), 2): event}
    assert lanes.decode_avm([1, log.hex()], lanes.avm_events(table), {}) == [
        "0x" + lanes.app_identity(1).hex(), "Burn", ["0x" + who[-20:].hex(), "0x" + tag.hex(), 7, "0x0102"]]


def test_signed_message_address_mapping_is_explicit_and_local(tmp_path):
    from build_v2_avm import apply_patches

    path = tmp_path / "AddressUtils.sol"
    original = "function toAddress(bytes32 _buf) returns (address) { return address(uint160(uint256(_buf))); }"
    path.write_text(original)
    assert apply_patches(tmp_path, "cctp2_transmitter") == []
    assert path.read_text() == original
    address = "0x28b5a0e9c621a5badaa536219b3a228c8168cf5d"
    patches = apply_patches(tmp_path, "cctp2_transmitter", {address: 123})
    changed = path.read_text()
    assert len(patches) == 1 and patches[0].startswith("P3")
    assert "bytes32 _replayAddress = bytes32(uint256(uint160(uint256(_buf))));" in changed
    assert f'if (_replayAddress == hex"{bytes(12).hex() + address[2:]}") return address(uint160(123));' in changed
    assert "return address(uint160(uint256(_buf)));" in changed


def test_signed_message_address_mapping_rejects_changed_source(tmp_path):
    from build_v2_avm import apply_patches

    (tmp_path / "AddressUtils.sol").write_text("function toAddress(bytes32 x) {}")
    with pytest.raises(ValueError, match="expected one AddressUtils.toAddress return"):
        apply_patches(tmp_path, "cctp2_transmitter", {"0x" + "11" * 20: 123})
