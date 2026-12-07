// Storage → memory copies larger than one 4 KB AVM value (a storage array
// copy over 127 words used to revert).
contract StorageCopy {
    struct P { uint64 a; uint256 b; }
    uint256[] arr;
    uint8[] small;
    P[] ps;
    uint256[][] nested;
    uint256[300] fixedBig;
    address[] addrs;
    bool[] flags;
    int16[] signedArr;
    bytes4[] tags;
    bytes blob;
    string text;
    struct Q { uint256 a; uint128 b; int64 c; bytes4 d; uint256 e; }
    Q[] qs;

    function fill(uint256 n) external {
        for (uint256 i = 0; i < n; i++) {
            arr.push(i * 3 + 1);
            small.push(uint8(i));
            addrs.push(address(uint160(i + 0x1000)));
            flags.push(i % 3 == 0);
            signedArr.push(int16(int256(i)) - 300);
            tags.push(bytes4(uint32(i * 0x01010101)));
        }
    }
    function fillStructs(uint256 n) external {
        for (uint256 i = 0; i < n; i++) ps.push(P(uint64(i), i * 7));
    }
    function fillNested(uint256 rows, uint256 cols) external {
        for (uint256 r = 0; r < rows; r++) {
            uint256 row = nested.length;
            nested.push();
            for (uint256 c = 0; c < cols; c++) nested[row].push(row * 1000 + c);
        }
    }
    function fillQ(uint256 n) external {
        for (uint256 i = 0; i < n; i++) qs.push(Q(i * 13, uint128(i + 7), -int64(int256(i)), bytes4(uint32(i * 0x01000001)), i));
    }
    function copyQ() external view returns (uint256 s, int256 t, uint256 len) {
        Q[] memory a = qs;
        for (uint256 i = 0; i < a.length; i += 3) {
            s += a[i].a + a[i].b + uint32(a[i].d) + a[i].e * (i + 1);
            t += a[i].c;
        }
        len = a.length;
    }
    function fillFixed() external { for (uint256 i = 0; i < 300; i++) fixedBig[i] = i + 5; }
    function fillBytes(uint256 n) external {
        for (uint256 i = 0; i < n; i++) {
            uint256 k = bytes(blob).length;
            blob.push(bytes1(uint8(k * 7 + 1)));
            bytes(text).push(bytes1(uint8(65 + k % 26)));
        }
    }

    function sum(uint256[] memory a) internal pure returns (uint256 s) { for (uint256 i = 0; i < a.length; i++) s += a[i]; }
    function arrRef() internal view returns (uint256[] memory) { return arr; }

    function copySum() external view returns (uint256, uint256, uint256) {
        uint256[] memory a = arr;
        return (sum(a), a.length, a.length == 0 ? 0 : a[a.length - 1]);
    }
    function copyAssign() external view returns (uint256, uint256) {
        uint256[] memory a;
        a = arr;
        return (sum(a), a.length);
    }
    function copyArgument() external view returns (uint256) { return sum(arr); }
    function copyViaReturn() external view returns (uint256) { return sum(arrRef()); }
    function copyIsIndependent() external returns (uint256, uint256) {
        uint256[] memory a = arr;
        a[0] = 999;
        arr[1] = 555;
        return (arr[0], a[1]);
    }
    function copySmall() external view returns (uint256 s, uint256 len) {
        uint8[] memory a = small;
        for (uint256 i = 0; i < a.length; i++) s += a[i];
        len = a.length;
    }
    function copyStructs() external view returns (uint256 s, uint256 len) {
        P[] memory a = ps;
        for (uint256 i = 0; i < a.length; i += 5) s += a[i].a + a[i].b;
        len = a.length;
    }
    function copyNested() external view returns (uint256 s, uint256 rows) {
        uint256[][] memory a = nested;
        for (uint256 r = 0; r < a.length; r++) s += sum(a[r]);
        rows = a.length;
    }
    function copyFixed() external view returns (uint256, uint256) {
        uint256[300] memory a = fixedBig;
        uint256 s;
        for (uint256 i = 0; i < 300; i++) s += a[i];
        return (s, a[299]);
    }
    function copyAddrs() external view returns (uint256 s, uint256 len, address last) {
        address[] memory a = addrs;
        for (uint256 i = 0; i < a.length; i++) s += uint256(bytes32(abi.encode(a[i])));
        len = a.length;
        last = a[a.length - 1];
    }
    function copyFlags() external view returns (uint256 t, uint256 len) {
        bool[] memory a = flags;
        for (uint256 i = 0; i < a.length; i++) if (a[i]) t++;
        len = a.length;
    }
    function copySigned() external view returns (int256 s, uint256 len, int16 last) {
        int16[] memory a = signedArr;
        for (uint256 i = 0; i < a.length; i++) s += a[i];
        len = a.length;
        last = a[a.length - 1];
    }
    function copyTags() external view returns (uint256 x, uint256 len, bytes4 last) {
        bytes4[] memory a = tags;
        for (uint256 i = 0; i < a.length; i++) x ^= uint32(a[i]) + i;
        len = a.length;
        last = a[a.length - 1];
    }
    function copyBlob() external view returns (uint256 s, uint256 len, bytes1 last) {
        bytes memory b = blob;
        for (uint256 i = 0; i < b.length; i += 13) s += uint8(b[i]);
        len = b.length;
        if (len > 0) last = b[len - 1];
    }
    function copyText() external view returns (uint256 s, uint256 len) {
        string memory t = text;
        bytes memory b = bytes(t);
        for (uint256 i = 0; i < b.length; i += 11) s += uint8(b[i]) * (i % 7 + 1);
        len = b.length;
    }
    // Copies alone (opcode cost probes).
    function copyOnly(uint256 which) external view returns (uint256) {
        if (which == 0) { uint256[] memory a = arr; return a.length; }
        if (which == 1) { uint8[] memory a = small; return a.length; }
        if (which == 2) { address[] memory a = addrs; return a.length; }
        if (which == 3) { bool[] memory a = flags; return a.length; }
        if (which == 4) { P[] memory a = ps; return a.length; }
        if (which == 5) { uint256[][] memory a = nested; return a.length; }
        if (which == 6) { int16[] memory a = signedArr; return a.length; }
        if (which == 7) { bytes memory a = blob; return a.length; }
        return 0;
    }
    // Direct reads into the ABI value (small arrays only).
    function getSmall() external view returns (uint8[] memory) { return small; }
}

// A static 8 KB row copied to memory, then summed or returned.
contract StorageRow {
    uint256 head;
    uint256[256] row;

    function fillRow() external { for (uint256 i = 0; i < 256; i++) row[i] = i * 2 + 1; }
    function rowSum() external view returns (uint256 s, uint256 last) {
        uint256[256] memory a = row;
        for (uint256 i = 0; i < 256; i++) s += a[i];
        last = a[255];
    }
    function rowReturn() external view returns (uint256[256] memory) { return row; }
}

// Assembly reading a computed slot keeps per-word storage boxes: the copies
// read through the generic span reader.
contract PerWordCopy {
    struct P { uint64 a; uint256 b; }
    uint256[] arr;
    uint16[] small;
    P[] ps;
    bytes blob;

    function fill(uint256 n) external {
        for (uint256 i = 0; i < n; i++) {
            arr.push(i * 5 + 2);
            small.push(uint16(i * 3));
            ps.push(P(uint64(i), i * 11));
            blob.push(bytes1(uint8(i * 7 + 3)));
        }
    }
    function raw(uint256 slot) external view returns (uint256 v) { assembly { v := sload(slot) } }
    function copyArr() external view returns (uint256 s, uint256 len) {
        uint256[] memory a = arr;
        for (uint256 i = 0; i < a.length; i++) s += a[i] * (i + 1);
        len = a.length;
    }
    function copySmall() external view returns (uint256 s, uint256 len) {
        uint16[] memory a = small;
        for (uint256 i = 0; i < a.length; i++) s += uint256(a[i]) * (i + 1);
        len = a.length;
    }
    function copyStructs() external view returns (uint256 s, uint256 len) {
        P[] memory a = ps;
        for (uint256 i = 0; i < a.length; i++) s += (a[i].a + a[i].b) * (i + 1);
        len = a.length;
    }
    function copyBlob() external view returns (uint256 s, uint256 len) {
        bytes memory a = blob;
        for (uint256 i = 0; i < a.length; i++) s += uint8(a[i]) * (i + 1);
        len = a.length;
    }
}
