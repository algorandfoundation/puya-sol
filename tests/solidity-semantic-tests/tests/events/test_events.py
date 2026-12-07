"""Tests for the events category."""
import base64


from algosdk import encoding
from framework import lpad, rpad, as_int, arc4_event_log, arc4_selector

_RETURN = bytes.fromhex("151f7c75")


def _events(r):
    """Event logs of a call: r.logs minus a non-void method's return record."""
    if r.abi_return is None:
        return r.logs
    assert r.logs[-1].startswith(_RETURN)
    return r.logs[:-1]


def _deploy_logs(harness, path):
    """Deploy `path`; return the logs of the app's create and __postInit txns."""
    import msgpack
    algod = harness.localnet.algod
    first = algod.status()["last-round"] + 1
    app = harness.compile_and_deploy(path)
    logs = []
    for rnd in range(first, algod.status()["last-round"] + 1):
        block = msgpack.unpackb(algod.block_info(round_num=rnd, response_format="msgpack"),
                                raw=True, strict_map_key=False)
        for t in block[b"block"].get(b"txns", []):
            if app.app_id in (t.get(b"apid"), t[b"txn"].get(b"apid")):
                logs += t.get(b"dt", {}).get(b"lg", [])
    return logs


def test_emit_three_identical_events(harness):
    app = harness.compile_and_deploy("events/contracts/emit_three_identical_events.sol")
    # terminate() ->
    # ~ emit Terminated()
    # ~ emit Terminated()
    # ~ emit Terminated()
    r = harness.call(app, "terminate()")
    assert _events(r) == [arc4_event_log("Terminated()")] * 3

def test_emit_two_identical_events(harness):
    app = harness.compile_and_deploy("events/contracts/emit_two_identical_events.sol")
    # terminate() ->
    # ~ emit Terminated()
    # ~ emit Terminated()
    r = harness.call(app, "terminate()")
    assert _events(r) == [arc4_event_log("Terminated()")] * 2

def test_event(harness):
    app = harness.compile_and_deploy("events/contracts/event.sol")
    # deposit(bytes32,bool), 18 wei: 0x1234, true ->
    r = harness.call(app, "deposit(bytes32,bool)", (4660).to_bytes(32, "big"), True, payment_wei=18)
    # (void return — call succeeding is the assertion)
    # deposit(bytes32,bool), 18 wei: 0x1234, false ->
    harness.call(app, "deposit(bytes32,bool)", (4660).to_bytes(32, "big"), False, payment_wei=18)
    # (void return — call succeeding is the assertion)

def test_event_access_through_base_name_emit(harness):
    app = harness.compile_and_deploy("events/contracts/event_access_through_base_name_emit.sol")
    # f() -> 1
    # ~ emit x()
    r = harness.call(app, "f()")
    assert as_int(r.abi_return) == 1
    assert _events(r) == [arc4_event_log("x()")]

def test_event_anonymous(harness):
    app = harness.compile_and_deploy("events/contracts/event_anonymous.sol")
    # deposit() ->
    # ~ emit <anonymous>
    r = harness.call(app, "deposit()")
    # An anonymous event has no selector: an empty record.
    assert _events(r) == [b""]

def test_event_anonymous_with_signature_collision(harness):
    app = harness.compile_and_deploy("events/contracts/event_anonymous_with_signature_collision.sol")
    # deposit(bytes32), 18 wei: 0x1234 ->
    # ~ emit <anonymous>: #0x2012159ca6b6372f102c535a4814d13a00bfc5568ddfd72151364061b00355d1, #0x1234, 0x12
    r = harness.call(app, "deposit(bytes32)", (4660).to_bytes(32, "big"), payment_wei=18)
    # Anonymous events log their encoded fields without a selector.
    assert _events(r) == [arc4_event_log(
        "Deposit(uint256,byte[32],uint256)",
        [0x2012159ca6b6372f102c535a4814d13a00bfc5568ddfd72151364061b00355d1, (4660).to_bytes(32, "big"), 18])[4:]]

def test_event_anonymous_with_signature_collision2(harness):
    app = harness.compile_and_deploy("events/contracts/event_anonymous_with_signature_collision2.sol")
    # deposit(bytes32), 18 wei: 0x1234 ->
    # ~ emit Withdraw(uint256,string): #0x1234, 0x12
    r = harness.call(app, "deposit(bytes32)", (4660).to_bytes(32, "big"), payment_wei=18)
    # Anonymous events log their encoded fields without a selector.
    assert _events(r) == [arc4_event_log(
        "Deposit(uint256,byte[32],uint256)",
        [0x5ddaa77ac5bda319ba947e31bee594711f39ed1b20d079d438dbad5ed729fb30, (4660).to_bytes(32, "big"), 18])[4:]]

def test_event_anonymous_with_topics(harness):
    app = harness.compile_and_deploy("events/contracts/event_anonymous_with_topics.sol")
    # deposit(bytes32), 18 wei: 0x1234 ->
    # ~ emit <anonymous>: #0x1212121212121212121212121212120000000012, #0x1234, #0x12, #0x02, "abc"
    r = harness.call(app, "deposit(bytes32)", (4660).to_bytes(32, "big"), payment_wei=18)
    # Anonymous events log their encoded fields without a selector; msg.sender is the LocalNet account.
    assert _events(r) == [arc4_event_log(
        "Deposit(address,byte[32],uint256,uint256,byte[32])",
        [harness.localnet.account.address, (4660).to_bytes(32, "big"), 18, 2, rpad("abc")])[4:]]

def test_event_constructor(harness):
    # constructor()
    # ~ emit Deposit(address,bytes32,uint256): #0x1212121212121212121212121212120000000012, #"abc", 0x07
    logs = _deploy_logs(harness, "events/contracts/event_constructor.sol")
    # msg.sender is the LocalNet account.
    assert logs == [arc4_event_log(
        "Deposit(address,byte[32],uint256)", [harness.localnet.account.address, rpad("abc"), 7])]

def test_event_dynamic_array_memory(harness):
    app = harness.compile_and_deploy("events/contracts/event_dynamic_array_memory.sol")
    # createEvent(uint256): 42 ->
    # ~ emit E(uint256[]): 0x20, 0x03, 0x2a, 0x2b, 0x2c
    r = harness.call(app, "createEvent(uint256)", 42)
    assert _events(r) == [arc4_event_log("E(uint256[])", [[42, 43, 44]])]

def test_event_dynamic_array_memory_v2(harness):
    app = harness.compile_and_deploy("events/contracts/event_dynamic_array_memory_v2.sol")
    # createEvent(uint256): 42 ->
    # ~ emit E(uint256[]): 0x20, 0x03, 0x2a, 0x2b, 0x2c
    r = harness.call(app, "createEvent(uint256)", 42)
    assert _events(r) == [arc4_event_log("E(uint256[])", [[42, 43, 44]])]

def test_event_dynamic_array_storage(harness):
    app = harness.compile_and_deploy("events/contracts/event_dynamic_array_storage.sol")
    # createEvent(uint256): 42 ->
    # ~ emit E(uint256[]): 0x20, 0x03, 0x2a, 0x2b, 0x2c
    r = harness.call(app, "createEvent(uint256)", 42)
    assert _events(r) == [arc4_event_log("E(uint256[])", [[42, 43, 44]])]

def test_event_dynamic_array_storage_v2(harness):
    app = harness.compile_and_deploy("events/contracts/event_dynamic_array_storage_v2.sol")
    # createEvent(uint256): 42 ->
    # ~ emit E(uint256[]): 0x20, 0x03, 0x2a, 0x2b, 0x2c
    r = harness.call(app, "createEvent(uint256)", 42)
    assert _events(r) == [arc4_event_log("E(uint256[])", [[42, 43, 44]])]

def test_event_dynamic_nested_array_memory_v2(harness):
    app = harness.compile_and_deploy("events/contracts/event_dynamic_nested_array_memory_v2.sol")
    # createEvent(uint256): 42 ->
    # ~ emit E(uint256[][]): 0x20, 0x02, 0x40, 0xa0, 0x02, 0x2a, 0x2b, 0x02, 0x2c, 0x2d
    r = harness.call(app, "createEvent(uint256)", 42)
    assert _events(r) == [arc4_event_log("E(uint256[][])", [[[42, 43], [44, 45]]])]

def test_event_dynamic_nested_array_storage_v2(harness):
    app = harness.compile_and_deploy("events/contracts/event_dynamic_nested_array_storage_v2.sol")
    # createEvent(uint256): 42 ->
    # ~ emit E(uint256[][]): 0x20, 0x02, 0x40, 0xa0, 0x02, 0x2a, 0x2b, 0x02, 0x2c, 0x2d
    r = harness.call(app, "createEvent(uint256)", 42)
    assert _events(r) == [arc4_event_log("E(uint256[][])", [[[42, 43], [44, 45]]])]

def test_event_emit(harness):
    app = harness.compile_and_deploy("events/contracts/event_emit.sol")
    # deposit(bytes32), 18 wei: 0x1234 ->
    # ~ emit Deposit(address,bytes32,uint256): #0x1212121212121212121212121212120000000012, #0x1234, 0x12
    r = harness.call(app, "deposit(bytes32)", (4660).to_bytes(32, "big"), payment_wei=18)
    # msg.sender is the LocalNet account.
    assert _events(r) == [arc4_event_log(
        "Deposit(address,byte[32],uint256)",
        [harness.localnet.account.address, (4660).to_bytes(32, "big"), 18])]

def test_event_emit_file_level(harness):
    app = harness.compile_and_deploy("events/contracts/event_emit_file_level.sol")
    # deposit(bytes32), 18 wei: 0x1234 ->
    # ~ emit Deposit(address,bytes32,uint256): #0x1212121212121212121212121212120000000012, #0x1234, 0x12
    r = harness.call(app, "deposit(bytes32)", (4660).to_bytes(32, "big"), payment_wei=18)
    # msg.sender is the LocalNet account.
    assert _events(r) == [arc4_event_log(
        "Deposit(address,byte[32],uint256)",
        [harness.localnet.account.address, (4660).to_bytes(32, "big"), 18])]

def test_event_emit_from_a_foreign_contract(harness):
    app = harness.compile_and_deploy("events/contracts/event_emit_from_a_foreign_contract.sol")
    # test() ->
    # ~ emit E()
    r = harness.call(app, "test()")
    assert _events(r) == [arc4_event_log("E()")]

def test_event_emit_from_a_foreign_contract_same_name(harness):
    app = harness.compile_and_deploy("events/contracts/event_emit_from_a_foreign_contract_same_name.sol")
    # test() ->
    # ~ emit E(uint256): 0x01
    # ~ emit E(uint256): 0x02
    r = harness.call(app, "test()")
    assert _events(r) == [arc4_event_log("E(uint256)", [1]), arc4_event_log("E(uint256)", [2])]

def test_event_emit_from_module_via_member_access(harness):
    app = harness.compile_and_deploy("events/contracts/event_emit_from_module_via_member_access.sol")
    # returnAddress() ->
    # ~ emit Transfer(address,address,uint256): #0x0b, #0x0c, 0x0d
    # ~ emit Transfer(address,address,uint256): #0x0e, #0x0f, 0x10
    # ~ emit Transfer(address,address,uint256): #0x11, #0x12, 0x13
    r = harness.call(app, "returnAddress()")
    assert _events(r) == [
        arc4_event_log("Transfer(address,address,uint256)", [lpad(a), lpad(b), v])
        for a, b, v in [(0x0b, 0x0c, 0x0d), (0x0e, 0x0f, 0x10), (0x11, 0x12, 0x13)]]

def test_event_emit_from_other_contract(harness):
    app = harness.compile_and_deploy("events/contracts/event_emit_from_other_contract.sol")
    # deposit(bytes32), 18 wei: 0x1234 ->
    # ~ emit Deposit(address,bytes32,uint256) from 0x137aa4dfc0911524504fcd4d98501f179bc13b4a: #0xc06afe3a8444fc0004668591e8306bfb9968e79e, #0x1234, 0x00
    r = harness.call(app, "deposit(bytes32)", (4660).to_bytes(32, "big"), payment_wei=18)
    assert _events(r) == []
    # D logs in its own inner app call; D is the app C created and msg.sender is C's
    # address as the compiler gives it (24 zero bytes ++ app id).
    [inner] = r.raw_response.abi_results[-1].tx_info["inner-txns"]
    d_id = inner["txn"]["txn"]["apid"]
    assert harness.localnet.algod.application_info(d_id)["params"]["creator"] == app.app_addr
    assert [base64.b64decode(log) for log in inner["logs"]] == [arc4_event_log(
        "Deposit(address,byte[32],uint256)", [bytes(24) + app.app_id.to_bytes(8, "big"), (4660).to_bytes(32, "big"), 0])]

def test_event_emit_interface_event_via_library(harness):
    app = harness.compile_and_deploy("events/contracts/event_emit_interface_event_via_library.sol")
    # g() ->
    # ~ emit E()
    r = harness.call(app, "g()")
    assert _events(r) == [arc4_event_log("E()")]

def test_event_emit_via_interface(harness):
    app = harness.compile_and_deploy("events/contracts/event_emit_via_interface.sol")
    # emitEvent(uint256): 100 ->
    # ~ emit Event(address,uint256): #0x1212121212121212121212121212120000000012, 0x64
    r = harness.call(app, "emitEvent(uint256)", 100)
    # msg.sender is the LocalNet account.
    assert _events(r) == [arc4_event_log("Event(address,uint256)", [harness.localnet.account.address, 100])]

def test_event_indexed_function(harness):
    app = harness.compile_and_deploy("events/contracts/event_indexed_function.sol")
    # f() ->
    # ~ emit Test(function): #0x123426121ff00000000000000000
    r = harness.call(app, "f()")
    # EVM_DIVERGENCE: external function values are app id (8 bytes) ++ ARC-4 selector.
    assert _events(r) == [arc4_event_log("Test(byte[12])", [lpad(0x1234, 8) + arc4_selector("f()void")])]

def test_event_indexed_function2(harness):
    app = harness.compile_and_deploy("events/contracts/event_indexed_function2.sol")
    # f1() ->
    # ~ emit TestA(function): #0x1234c27fc3050000000000000000
    r = harness.call(app, "f1()")
    # EVM_DIVERGENCE: external function values are app id (8 bytes) ++ ARC-4 selector.
    assert _events(r) == [arc4_event_log("TestA(byte[12])", [lpad(0x1234, 8) + arc4_selector("f1()void")])]
    # f2(uint256): 1 ->
    # ~ emit TestB(function): #0x1234bf3724af0000000000000000
    r = harness.call(app, "f2(uint256)", 1)
    assert _events(r) == [arc4_event_log(
        "TestB(byte[12])", [lpad(0x1234, 8) + arc4_selector("f2(uint256)void")])]

def test_event_indexed_mixed(harness):
    app = harness.compile_and_deploy("events/contracts/event_indexed_mixed.sol")
    # deposit() ->
    # ~ emit E(uint256,uint256,uint256,bytes): #0x02, 0x01, 0x03, 0x60, 0x03, "def"
    r = harness.call(app, "deposit()")
    # EVM_DIVERGENCE: no topics; all params are logged in declaration order.
    assert _events(r) == [arc4_event_log("E(uint256,uint256,uint256,byte[])", [1, 2, 3, b"def"])]

def test_event_indexed_string(harness):
    app = harness.compile_and_deploy("events/contracts/event_indexed_string.sol")
    # deposit() ->
    # ~ emit E(string,uint256[4]): #0xa7fb06bb999a5eb9aff9e0779953f4e1e4ce58044936c2f51c7fb879b85c08bd, #0xe755d8cc1a8cde16a2a31160dcd8017ac32d7e2f13215b29a23cdae40a78aa81
    r = harness.call(app, "deposit()")
    # EVM_DIVERGENCE: indexed reference-type params carry the value, not its keccak256 topic.
    assert _events(r) == [arc4_event_log("E(string,uint256[4])", [bytes(range(90)).decode(), [4, 5, 6, 7]])]

def test_event_lots_of_data(harness):
    app = harness.compile_and_deploy("events/contracts/event_lots_of_data.sol")
    # deposit(bytes32), 18 wei: 0x1234 ->
    # ~ emit Deposit(address,bytes32,uint256,bool): 0x1212121212121212121212121212120000000012, 0x1234, 0x12, true
    r = harness.call(app, "deposit(bytes32)", (4660).to_bytes(32, "big"), payment_wei=18)
    # msg.sender is the LocalNet account.
    assert _events(r) == [arc4_event_log(
        "Deposit(address,byte[32],uint256,bool)",
        [harness.localnet.account.address, (4660).to_bytes(32, "big"), 18, True])]

def test_event_no_arguments(harness):
    app = harness.compile_and_deploy("events/contracts/event_no_arguments.sol")
    # deposit() ->
    # ~ emit Deposit()
    r = harness.call(app, "deposit()")
    assert _events(r) == [arc4_event_log("Deposit()")]

def test_event_really_lots_of_data(harness):
    app = harness.compile_and_deploy("events/contracts/event_really_lots_of_data.sol")
    # deposit() ->
    # ~ emit Deposit(uint256,bytes,uint256): 0x0a, 0x60, 0x0f, 0x04, 0xd0e30db000000000000000000000000000000000000000000000000000000000
    r = harness.call(app, "deposit()")
    # EVM_DIVERGENCE: msg.data is the routed ARC-4 selector (sha512_256).
    assert _events(r) == [arc4_event_log(
        "Deposit(uint256,byte[],uint256)", [10, arc4_selector("deposit()void"), 15])]

def test_event_really_lots_of_data_from_storage(harness):
    app = harness.compile_and_deploy("events/contracts/event_really_lots_of_data_from_storage.sol")
    # deposit() ->
    # ~ emit Deposit(uint256,bytes,uint256): 0x0a, 0x60, 0x0f, 0x03, "ABC"
    r = harness.call(app, "deposit()")
    assert _events(r) == [arc4_event_log("Deposit(uint256,byte[],uint256)", [10, b"ABC", 15])]

def test_event_really_really_lots_of_data_from_storage(harness):
    app = harness.compile_and_deploy("events/contracts/event_really_really_lots_of_data_from_storage.sol")
    # deposit() ->
    # ~ emit Deposit(uint256,bytes,uint256): 0x0a, 0x60, 0x0f, 0x1f, "ABC\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0Z"
    r = harness.call(app, "deposit()")
    assert _events(r) == [arc4_event_log(
        "Deposit(uint256,byte[],uint256)", [10, b"ABC" + bytes(27) + b"Z", 15])]

def test_event_selector(harness):
    app = harness.compile_and_deploy("events/contracts/event_selector.sol")
    # test1() -> 0x92bbf6e823a631f3c8e09b1c8df90f378fb56f7fbc9701827e1ff8aad7f6a028, 0x2ff0672f372fbe844b353429d4510ea5e43683af134c54f75f789ff57bc0c0, 0x92bbf6e823a631f3c8e09b1c8df90f378fb56f7fbc9701827e1ff8aad7f6a028, 0x92bbf6e823a631f3c8e09b1c8df90f378fb56f7fbc9701827e1ff8aad7f6a028
    r = harness.call(app, "test1()")
    # EVM_DIVERGENCE: event selectors are 32-byte sha512_256 on AVM.
    from framework import arc4_event_topic
    e0, eu = arc4_event_topic("E()"), arc4_event_topic("E(uint256)")
    assert tuple(as_int(x) for x in r.abi_return) == (e0, eu, e0, e0)
    assert _events(r) == []
    # test2() -> 0x92bbf6e823a631f3c8e09b1c8df90f378fb56f7fbc9701827e1ff8aad7f6a028, 0x2ff0672f372fbe844b353429d4510ea5e43683af134c54f75f789ff57bc0c0, 0x92bbf6e823a631f3c8e09b1c8df90f378fb56f7fbc9701827e1ff8aad7f6a028, 0x92bbf6e823a631f3c8e09b1c8df90f378fb56f7fbc9701827e1ff8aad7f6a028, 0x92bbf6e823a631f3c8e09b1c8df90f378fb56f7fbc9701827e1ff8aad7f6a028
    r = harness.call(app, "test2()")
    assert tuple(as_int(x) for x in r.abi_return) == (e0, eu, e0, e0, e0)
    assert _events(r) == []
    # test3() -> 0x28811f5935c16a099486acb976b3a6b4942950a1425a74e9eb3e9b7f7135e12a
    r = harness.call(app, "test3()")
    assert as_int(r.abi_return) == arc4_event_topic("F()")
    assert _events(r) == []

def test_event_selector_file_level(harness):
    app = harness.compile_and_deploy("events/contracts/event_selector_file_level.sol")
    # main() -> 0x92bbf6e823a631f3c8e09b1c8df90f378fb56f7fbc9701827e1ff8aad7f6a028, 0x92bbf6e823a631f3c8e09b1c8df90f378fb56f7fbc9701827e1ff8aad7f6a028
    r = harness.call(app, "main()")
    # EVM_DIVERGENCE: sha512_256 event selectors.
    from framework import arc4_event_topic
    e0 = arc4_event_topic("E()")
    assert tuple(as_int(x) for x in r.abi_return) == (e0, e0)
    assert _events(r) == []

def test_event_shadowing_file_level(harness):
    app = harness.compile_and_deploy("events/contracts/event_shadowing_file_level.sol")
    # main() -> 0x3e9992c940c54ea252d3a34557cc3d3014281525c43d694f89d5f3dfd820b07d, 0x3e9992c940c54ea252d3a34557cc3d3014281525c43d694f89d5f3dfd820b07d, 0x92bbf6e823a631f3c8e09b1c8df90f378fb56f7fbc9701827e1ff8aad7f6a028
    r = harness.call(app, "main()")
    # EVM_DIVERGENCE: sha512_256 event selectors.
    from framework import arc4_event_topic
    es, e0 = arc4_event_topic("E(string)"), arc4_event_topic("E()")
    assert tuple(as_int(x) for x in r.abi_return) == (es, es, e0)
    assert _events(r) == []
    # k_main() -> 0x92bbf6e823a631f3c8e09b1c8df90f378fb56f7fbc9701827e1ff8aad7f6a028, 0x3e9992c940c54ea252d3a34557cc3d3014281525c43d694f89d5f3dfd820b07d, 0x92bbf6e823a631f3c8e09b1c8df90f378fb56f7fbc9701827e1ff8aad7f6a028
    r = harness.call(app, "k_main()")
    assert tuple(as_int(x) for x in r.abi_return) == (e0, es, e0)
    assert _events(r) == []

def test_event_signature_in_library(harness):
    # constructor()
    # ~ emit E((uint8,int16),(uint8,int16)): #0xad3228b676f7d3cd4284a5443f17f1962b36e491b30a40b2405849e597ba5fb5, 0x00, 0x00
    logs = _deploy_logs(harness, "events/contracts/event_signature_in_library.sol")
    # EVM_DIVERGENCE: indexed reference-type params carry the value, not its keccak256 topic.
    assert logs == [arc4_event_log("E((uint8,int16),(uint8,int16))", [[0, 0], [0, 0]])]

def test_event_static_calldata_uint_array_and_dynamic_array(harness):
    app = harness.compile_and_deploy("events/contracts/event_static_calldata_uint_array_and_dynamic_array.sol")
    # f(uint256[],uint256[1]): 0x40, 0xff, 1, 0xffff ->
    # ~ emit E(uint256[],uint256[1]): 0x40, 0xff, 0x01, 0xffff
    r = harness.call(app, "f(uint256[],uint256[1])", [0xffff], [0xff])
    assert _events(r) == [arc4_event_log("E(uint256[],uint256[1])", [[0xffff], [0xff]])]

def test_event_string(harness):
    app = harness.compile_and_deploy("events/contracts/event_string.sol")
    # deposit() ->
    # ~ emit E(string): 0x20, 0x0b, "HELLO WORLD"
    r = harness.call(app, "deposit()")
    assert _events(r) == [arc4_event_log("E(string)", ["HELLO WORLD"])]

def test_event_struct_memory_v2(harness):
    app = harness.compile_and_deploy("events/contracts/event_struct_memory_v2.sol")
    # createEvent(uint256): 42 ->
    # ~ emit E((uint256)): 0x2a
    r = harness.call(app, "createEvent(uint256)", 42)
    assert _events(r) == [arc4_event_log("E((uint256))", [[42]])]

def test_event_struct_storage_v2(harness):
    app = harness.compile_and_deploy("events/contracts/event_struct_storage_v2.sol")
    # createEvent(uint256): 42 ->
    # ~ emit E((uint256)): 0x2a
    r = harness.call(app, "createEvent(uint256)", 42)
    assert _events(r) == [arc4_event_log("E((uint256))", [[42]])]

def test_events_with_same_name(harness):
    app = harness.compile_and_deploy("events/contracts/events_with_same_name.sol")
    addr = encoding.encode_address((459633024808244335532108103627335112557220718984).to_bytes(32, "big"))
    # deposit() -> 1
    # ~ emit Deposit()
    r = harness.call(app, "deposit()")
    assert as_int(r.abi_return) == 1
    assert _events(r) == [arc4_event_log("Deposit()")]
    # deposit(address): 0x5082a85c489be6aa0f2e6693bf09cc1bbd35e988 -> 2
    # ~ emit Deposit(address): 0x5082a85c489be6aa0f2e6693bf09cc1bbd35e988
    r = harness.call(app, "deposit(address)", addr)
    assert as_int(r.abi_return) == 2
    assert _events(r) == [arc4_event_log("Deposit(address)", [addr])]
    # deposit(address,uint256): 0x5082a85c489be6aa0f2e6693bf09cc1bbd35e988, 100 -> 3
    # ~ emit Deposit(address,uint256): 0x5082a85c489be6aa0f2e6693bf09cc1bbd35e988, 0x64
    r = harness.call(app, "deposit(address,uint256)", addr, 100)
    assert as_int(r.abi_return) == 3
    assert _events(r) == [arc4_event_log("Deposit(address,uint256)", [addr, 100])]
    # deposit(address,bool): 0x5082a85c489be6aa0f2e6693bf09cc1bbd35e988, false -> 4
    # ~ emit Deposit(address,bool): 0x5082a85c489be6aa0f2e6693bf09cc1bbd35e988, false
    r = harness.call(app, "deposit(address,bool)", addr, False)
    assert as_int(r.abi_return) == 4
    assert _events(r) == [arc4_event_log("Deposit(address,bool)", [addr, False])]

def test_events_with_same_name_file_level(harness):
    app = harness.compile_and_deploy("events/contracts/events_with_same_name_file_level.sol")
    addr = encoding.encode_address((459633024808244335532108103627335112557220718984).to_bytes(32, "big"))
    # deposit() -> 1
    # ~ emit Deposit()
    r = harness.call(app, "deposit()")
    assert as_int(r.abi_return) == 1
    assert _events(r) == [arc4_event_log("Deposit()")]
    # deposit(address): 0x5082a85c489be6aa0f2e6693bf09cc1bbd35e988 -> 2
    # ~ emit Deposit(address): 0x5082a85c489be6aa0f2e6693bf09cc1bbd35e988
    r = harness.call(app, "deposit(address)", addr)
    assert as_int(r.abi_return) == 2
    assert _events(r) == [arc4_event_log("Deposit(address)", [addr])]
    # deposit(address,uint256): 0x5082a85c489be6aa0f2e6693bf09cc1bbd35e988, 100 -> 3
    # ~ emit Deposit(address,uint256): 0x5082a85c489be6aa0f2e6693bf09cc1bbd35e988, 0x64
    r = harness.call(app, "deposit(address,uint256)", addr, 100)
    assert as_int(r.abi_return) == 3
    assert _events(r) == [arc4_event_log("Deposit(address,uint256)", [addr, 100])]
    # deposit(address,bool): 0x5082a85c489be6aa0f2e6693bf09cc1bbd35e988, false -> 4
    # ~ emit Deposit(address,bool): 0x5082a85c489be6aa0f2e6693bf09cc1bbd35e988, false
    r = harness.call(app, "deposit(address,bool)", addr, False)
    assert as_int(r.abi_return) == 4
    assert _events(r) == [arc4_event_log("Deposit(address,bool)", [addr, False])]

def test_events_with_same_name_inherited_emit(harness):
    app = harness.compile_and_deploy("events/contracts/events_with_same_name_inherited_emit.sol")
    addr = encoding.encode_address((459633024808244335532108103627335112557220718984).to_bytes(32, "big"))
    # deposit() -> 1
    # ~ emit Deposit()
    r = harness.call(app, "deposit()")
    assert as_int(r.abi_return) == 1
    assert _events(r) == [arc4_event_log("Deposit()")]
    # deposit(address): 0x5082a85c489be6aa0f2e6693bf09cc1bbd35e988 -> 1
    # ~ emit Deposit(address): 0x5082a85c489be6aa0f2e6693bf09cc1bbd35e988
    r = harness.call(app, "deposit(address)", addr)
    assert as_int(r.abi_return) == 1
    assert _events(r) == [arc4_event_log("Deposit(address)", [addr])]
    # deposit(address,uint256): 0x5082a85c489be6aa0f2e6693bf09cc1bbd35e988, 100 -> 1
    # ~ emit Deposit(address,uint256): 0x5082a85c489be6aa0f2e6693bf09cc1bbd35e988, 0x64
    r = harness.call(app, "deposit(address,uint256)", addr, 100)
    assert as_int(r.abi_return) == 1
    assert _events(r) == [arc4_event_log("Deposit(address,uint256)", [addr, 100])]

def test_simple(harness):
    app = harness.compile_and_deploy("events/contracts/simple.sol")
    # f() ->
    # ~ emit E()
    # ~ emit E(uint256,uint256): 0x01, 0x02
    r = harness.call(app, "f()")
    assert _events(r) == [arc4_event_log("E()"), arc4_event_log("E(uint256,uint256)", [1, 2])]
