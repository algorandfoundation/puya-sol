// Storage references (locals, tuple bindings, parameters, returns, modifier
// and function-pointer parameters) to a static array too large to be a value:
// slot handles, like the state variable itself.
contract HugeStorageRef {
    uint256[4][2**240] big;
    mapping(uint256 => uint256[4][2**200]) m;
    uint256[4][2**240] other;

    modifier touches(uint256[4][2**240] storage x, uint256 i) { x[i][0] += 1; _; }

    function pick(bool second) internal view returns (uint256[4][2**240] storage) { return second ? other : big; }
    function pair() internal view returns (uint256[4][2**240] storage a, uint256[4][2**240] storage b) { a = big; b = other; }
    function put(uint256[4][2**240] storage x, uint256 i, uint256 j, uint256 v) internal { x[i][j] = v; }

    function local(uint256 i, uint256 v) external returns (uint256) {
        uint256[4][2**240] storage x = big;
        x[i][3] = v;
        return big[i][3];
    }
    function mapped(uint256 k, uint256 i, uint256 v) external returns (uint256) {
        uint256[4][2**200] storage x = m[k];
        x[i][1] = v;
        return m[k][i][1];
    }
    function tuple(uint256 i) external returns (uint256, uint256) {
        (uint256[4][2**240] storage a, uint256[4][2**240] storage b) = pair();
        a[i][0] = 11;
        b[i][0] = 22;
        return (big[i][0], other[i][0]);
    }
    function viaParam(uint256 i, uint256 v) external returns (uint256) {
        put(other, i, 2, v);
        return other[i][2];
    }
    function viaReturn(bool second, uint256 i, uint256 v) external returns (uint256, uint256) {
        pick(second)[i][1] = v;
        return (big[i][1], other[i][1]);
    }
    function reassign(uint256 i) external returns (uint256) {
        uint256[4][2**240] storage x = big;
        x = other;
        x[i][3] = 77;
        return other[i][3];
    }
    function viaModifier(uint256 i) external touches(big, i) returns (uint256) { return big[i][0]; }
    function viaPointer(uint256 i, uint256 v) external returns (uint256) {
        function (uint256[4][2**240] storage, uint256, uint256, uint256) internal f = put;
        f(big, i, 0, v);
        return big[i][0];
    }
    function clear(uint256 i) external returns (uint256, uint256) {
        uint256[4][2**240] storage x = big;
        delete x[i];
        return (big[i][0], big[i][3]);
    }
    function row(uint256 i) external view returns (uint256, uint256, uint256, uint256) {
        uint256[4][2**240] storage x = big;
        uint256[4] memory r = x[i];
        return (r[0], r[1], r[2], r[3]);
    }
}

// storage/storage_boundary_delete_overflow_bug without its 8 KB row return: a row
// whose slots wrap past 2**256, written, partially assigned and deleted through locals.
contract BoundaryRow {
    mapping(string => uint256[256][2**240]) m;
    function getSlot() internal view returns (uint256) {
        uint256[256][2**240] storage _x = m["v 2.2.3"];
        uint256 slot;
        assembly { slot := _x.slot }
        assert(slot == 0xffdb3f1d9f54eb0b5012935c286c508459d381405d269e01c15f4ec2826edbbf);
        return slot;
    }
    function getIndex() internal view returns (uint256) {
        uint256 slot = getSlot();
        uint256 index = (type(uint256).max - slot) / 256;
        assert(index <= type(uint240).max);
        assert((type(uint256).max - slot + 1) % 256 != 0);
        return index;
    }
    function getArray() internal view returns (uint256[256][2**240] storage _x) {
        uint256 s = getSlot();
        assembly { _x.slot := s }
    }
    function fillArray() public {
        uint256[256][2**240] storage _x = getArray();
        for (uint i = 1; i < 256; i++) _x[getIndex()][i] = i;
    }
    function partialAssignArray() public {
        uint256[256][2**240] storage _x = getArray();
        _x[getIndex()] = [11, 22, 33, 44, 55, 66, 77, 88, 99];
    }
    function clearArray() public {
        uint256[256][2**240] storage _x = getArray();
        delete _x[getIndex()];
    }
    function cells() public view returns (uint256 sum, uint256 c0, uint256 c8, uint256 c9, uint256 c255) {
        uint256[256][2**240] storage _x = getArray();
        uint256 i = getIndex();
        for (uint256 j = 0; j < 256; j++) sum += _x[i][j];
        return (sum, _x[i][0], _x[i][8], _x[i][9], _x[i][255]);
    }
}
