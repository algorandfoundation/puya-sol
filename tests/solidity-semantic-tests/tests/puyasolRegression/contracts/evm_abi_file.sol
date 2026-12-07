// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

interface IThing {
    function ping() external;
}

contract AbiBase {
    event Stored(uint256 indexed slot, uint256 value);
    error Refused(uint256 code, string reason);

    uint256 public stored;

    function store(uint256 value) public virtual {
        stored = value;
        emit Stored(0, value);
    }
}

contract AbiShapes is AbiBase {
    enum Mode { Off, On }
    struct Point { int64 x; int64 y; }
    struct Path { string label; Point[] points; }

    event Walked(string label, Point last);

    mapping(uint256 => mapping(bytes32 => Point)) public grid;
    Point[] public trail;
    Mode public mode;
    bytes32 public immutable SEED;

    constructor(bytes32 seed, Point memory origin) payable {
        SEED = seed;
        trail.push(origin);
        grid[1][seed] = origin;
    }

    function store(uint256 value) public override {
        super.store(value + 1);
    }

    function add(uint256 a, uint256 b) external pure returns (uint256) {
        return a + b;
    }

    function add(Point calldata a, Point calldata b) external pure returns (Point memory sum) {
        sum = Point(a.x + b.x, a.y + b.y);
    }

    function describe(Path calldata path) external returns (string memory label, uint256 count, Point memory last) {
        label = path.label;
        count = path.points.length;
        last = path.points[count - 1];
        emit Walked(label, last);
    }

    function setMode(Mode next) external returns (Mode previous) {
        previous = mode;
        mode = next;
    }

    function echo(bytes calldata data, uint8[3] calldata triple, IThing thing)
        external pure returns (bytes memory, uint8[3] memory, IThing)
    {
        return (data, triple, thing);
    }

    function fail(uint256 code) external pure {
        revert Refused(code, "no");
    }

    receive() external payable {}

    fallback() external payable {}
}
