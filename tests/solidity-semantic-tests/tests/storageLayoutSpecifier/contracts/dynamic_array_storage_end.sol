// solc walks 1000 elements per call; 600 keep each call inside one AVM group's
// opcode pool (a push or pop on a hashed page costs ~240 opcodes).
contract C layout at 2**256 - 2 {
    uint[] array;

    function init() public {
        for (uint i = 0; i < 600; ++i)
            array.push(i + 1);
    }
    function validate() public {
        for (uint i = 0; i < 600; ++i)
            require(array[i] == i + 1);
    }
    function clear() public {
        for (uint i = 0; i < 600; ++i)
            array.pop();
    }
}
// ----
// init() ->
// gas irOptimized: 22738151
// gas legacy: 22699167
// gas legacyOptimized: 22541160
// validate() ->
// gas irOptimized: 2444232
// gas legacy: 2560245
// gas legacyOptimized: 2442238
// clear() ->
// gas irOptimized: 4449608
// gas legacy: 4300019
// gas legacyOptimized: 4302413
