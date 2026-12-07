// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

abstract contract Ticker {
    uint256 ticks;

    function tick() internal returns (uint256) { ticks += 1; return ticks; }
}

abstract contract First is Ticker {
    uint256 firstField = tick();
    uint256 firstA;
    uint256 firstB;
    uint256 firstBody;

    constructor(uint256 a, uint256 b) { firstA = a; firstB = b; firstBody = tick(); }
}

abstract contract Second is Ticker {
    uint256 secondField = tick();
    uint256 secondA;
    uint256 secondBody;

    constructor(uint256 a) { secondA = a; secondBody = tick(); }
}

/// Modifier arguments, base-constructor arguments and state-variable initializers. At construction `tick`
/// numbers the steps: each base's initializer, each base constructor's arguments and body, this contract's
/// initializers and its constructor's body. solc runs the arguments of `Second` before those of `First`: the
/// base listed last comes first, whatever the order in the constructor's own list.
/// The modifier cases set the state they read; the construction cases read what the constructor left.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderModifiers is First, Second {
    uint256 ownField = tick();
    uint256 ownSum = tick() * 10 + tick();
    uint256 ownBody;
    uint256 total;
    uint256 zero;
    uint256 seenA;
    uint256 seenB;

    constructor() First(tick(), tick() + ticks) Second(tick()) { ownBody = tick(); }

    function burn() internal returns (uint256) { total -= 1; return total; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }

    modifier seeded() { total = 10; seenA = 0; seenB = 0; _; }
    modifier keeps(uint256 a, uint256 b) { seenA = a; seenB = b; _; }
    modifier keepsFirst(uint256 a) { seenA = a; _; }
    modifier keepsSecond(uint256 b) { seenB = b; _; }
    modifier around(uint256 a) { seenA = a; _; seenB = a; }

    function construction_bases()
        external view returns (uint256, uint256, uint256, uint256, uint256, uint256, uint256)
    {
        return (firstField, firstA, firstB, firstBody, secondField, secondA, secondBody);
    }
    function construction_own() external view returns (uint256, uint256, uint256, uint256) {
        return (ownField, ownSum, ownBody, ticks);
    }

    function modifier_read_call() external seeded keeps(total, burn()) returns (uint256, uint256) {
        return (seenA, seenB);
    }
    function modifier_call_sub() external seeded keeps(burn(), total - 1) returns (uint256, uint256) {
        return (seenA, seenB);
    }
    function modifier_sub_call() external seeded keeps(total - 1, burn()) returns (uint256, uint256) {
        return (seenA, seenB);
    }
    function modifier_call_div() external seeded keeps(burn(), total / 2) returns (uint256, uint256) {
        return (seenA, seenB);
    }
    function modifier_call_conditional() external seeded keeps(burn(), total > 9 ? 1 : 2) returns (uint256, uint256) {
        return (seenA, seenB);
    }
    function modifier_two_call_sub()
        external seeded keepsFirst(burn()) keepsSecond(total - 1) returns (uint256, uint256)
    {
        return (seenA, seenB);
    }
    function modifier_two_sub_call()
        external seeded keepsFirst(total - 1) keepsSecond(burn()) returns (uint256, uint256)
    {
        return (seenA, seenB);
    }
    function modifier_sub_before_body() external seeded keepsSecond(total - 1) returns (uint256, uint256) {
        return (burn(), seenB);
    }
    function modifier_argument_kept_around_body() external seeded around(total - 1) returns (uint256 r) {
        r = burn() * 100 + seenA;
    }
    function modifier_parameter_call_sub(uint256 n)
        external seeded keeps(n + burn(), n + (total - 1)) returns (uint256, uint256)
    {
        return (seenA, seenB);
    }
    function modifier_fail_fail() external seeded keeps(fail(1), fail(2)) returns (uint256) { return seenA; }
    function modifier_fail_div() external seeded keeps(fail(1), total / zero) returns (uint256) { return seenA; }
    function modifier_div_fail() external seeded keeps(total / zero, fail(2)) returns (uint256) { return seenA; }
    function modifier_two_fail_fail() external seeded keepsFirst(fail(1)) keepsSecond(fail(2)) returns (uint256) {
        return seenA;
    }
    function modifier_fail_before_body() external seeded keepsFirst(fail(1)) returns (uint256) { return fail(2); }
}
