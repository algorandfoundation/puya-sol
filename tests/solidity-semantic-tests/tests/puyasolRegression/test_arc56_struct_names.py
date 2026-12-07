"""ARC-56 keeps one struct definition per name. Structs that share a simple name (`L1.S`, `L2.S`, `C.S`) were all
recorded as `S` with one field list, and two overloads with named results shared `fReturn`: a typed client read
the wrong fields. A repeated struct name now reaches the backend as solc's canonical name (Puya gives one of them
the short name and the others their qualified name), and an overload's result tuple carries its parameter tags.
Programs are unchanged."""

import json

FIXTURE = """// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;
library L1 { struct S { uint256 a; } }
library L2 { struct S { bool b; uint64 c; address d; } }
contract C {
    struct S { uint8 x; }
    struct Only { uint16 y; }
    function f(uint64 v) external pure returns (bool p, uint64 q) { p = v > 0; q = v; }
    function f(bool v) external pure returns (bool x, uint64 y, address z) { x = v; y = 7; z = address(0); }
    function single(uint64 v) external pure returns (bool p, uint64 q) { p = v > 0; q = v; }
    function g1(L1.S memory s) external pure returns (uint256) { return s.a; }
    function g2(L2.S memory s) external pure returns (uint64) { return s.c; }
    function g3(S memory s) external pure returns (uint8) { return s.x; }
    function g4(Only memory s) external pure returns (uint16) { return s.y; }
    function h1() external pure returns (L1.S memory s) { s.a = 5; }
}
"""


def test_repeated_struct_names_and_overload_results(harness, tmp_path):
    source = tmp_path / "structs.sol"
    source.write_text(FIXTURE)
    artifacts = harness.compile(source)
    spec = json.loads(artifacts.by_contract["C"]["arc56"].read_text())
    structs = {name: [(f["name"], f["type"]) for f in fields] for name, fields in spec["structs"].items()}
    methods = {m["name"] + "(" + ",".join(a["type"] for a in m["args"]) + ")": m for m in spec["methods"]}

    def argument(signature):
        return structs[methods[signature]["args"][0]["struct"]]

    def result(signature):
        return structs[methods[signature]["returns"]["struct"]]

    # Three structs named S: three definitions, each method naming its own.
    assert argument("g1((uint256))") == [("a", "uint256")]
    assert argument("g2((bool,uint64,address))") == [("b", "bool"), ("c", "uint64"), ("d", "address")]
    assert argument("g3((uint8))") == [("x", "uint8")]
    assert result("h1()") == [("a", "uint256")]
    assert {methods[s]["args"][0]["struct"] for s in ("g1((uint256))", "g2((bool,uint64,address))", "g3((uint8))")} \
        == {"S", "L1.S", "L2.S"}
    assert methods["g4((uint16))"]["args"][0]["struct"] == "Only" and structs["Only"] == [("y", "uint16")]
    # Two overloads with named results: two tuples; a function without overloads keeps `<f>Return`.
    assert methods["f(uint64)"]["returns"]["struct"] == "f_u64_Return"
    assert methods["f(bool)"]["returns"]["struct"] == "f_b_Return"
    assert result("f(uint64)") == [("p", "bool"), ("q", "uint64")]
    assert result("f(bool)") == [("x", "bool"), ("y", "uint64"), ("z", "address")]
    assert methods["single(uint64)"]["returns"]["struct"] == "singleReturn"
    app = harness.deploy(artifacts, "C")
    assert int(harness.call(app, "g1((uint256))", (9,)).abi_return) == 9
    assert int(harness.call(app, "g3((uint8))", (3,)).abi_return) == 3


GETTERS = """// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;
contract G {
    struct Point { uint64 x; uint64 y; }
    struct Person { string name; uint256 age; address wallet; uint256[] scores; }
    Point public origin;
    Person public admin;
    mapping(uint256 => Point) public points;
    constructor(uint64 x) payable { origin.x = x; }
    function move(Point memory p) external { origin = p; }
}
"""


def test_struct_getters_name_their_struct_and_post_init_is_described(harness, tmp_path):
    """A public struct variable's getter returns the struct's members: its ARC-56 struct is the struct's own when it
    returns them all, `<struct>Getter` when solc's getter leaves out an array or a mapping (all of them were
    `tuple`, one definition for every getter). `__postInit` says who calls it, when, and how often."""
    source = tmp_path / "getters.sol"
    source.write_text(GETTERS)
    spec = json.loads(harness.compile(source).by_contract["G"]["arc56"].read_text())
    structs = {name: [(f["name"], f["type"]) for f in fields] for name, fields in spec["structs"].items()}
    methods = {m["name"] + "(" + ",".join(a["type"] for a in m["args"]) + ")": m for m in spec["methods"]}
    assert methods["origin()"]["returns"]["struct"] == "Point"
    assert methods["points(uint256)"]["returns"]["struct"] == "Point"
    assert methods["move((uint64,uint64))"]["args"][0]["struct"] == "Point"
    assert structs["Point"] == [("x", "uint64"), ("y", "uint64")]
    assert methods["admin()"]["returns"]["struct"] == "PersonGetter"
    assert structs["PersonGetter"] == [("name", "string"), ("age", "uint256"), ("wallet", "address")]
    assert "tuple" not in structs
    description = methods["__postInit(uint64)"]["desc"]
    assert "once, from the creator" in description and "msg.value" in description
