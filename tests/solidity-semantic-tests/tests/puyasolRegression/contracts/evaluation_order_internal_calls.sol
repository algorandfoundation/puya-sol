// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

library Mixer {
    function mix(uint256 a, uint256 b) internal pure returns (uint256) { return a * 100 + b; }
    function mixPublic(uint256 a, uint256 b) public pure returns (uint256) { return a * 100 + b; }
}

/// The arguments of calls that stay in the contract: internal functions, function pointers, library functions
/// (internal, bound to a type, public), struct constructors and `new T[](n)`, with positional and with named
/// arguments, and a member or an element of a call's result beside further operands. `mix(a, b)` is
/// `a * 100 + b`. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderInternalCalls {
    using Mixer for uint256;

    struct Record { uint256 a; uint256 b; }
    struct Outer { Record inner; uint256 c; }

    uint256 total;
    uint256 zero;
    uint256 cursor;
    uint8 small;
    uint256[4] table;
    Record record;

    function burn() internal returns (uint256) { total -= 1; return total; }
    function bump() internal returns (uint8) { small += 1; return small; }
    function next() internal returns (uint256) { return cursor++; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }
    function mix(uint256 a, uint256 b) internal pure returns (uint256) { return a * 100 + b; }
    function mix3(uint256 a, uint256 b, uint256 c) internal pure returns (uint256) { return a * 10000 + b * 100 + c; }
    function mixer() internal returns (function(uint256, uint256) internal pure returns (uint256)) {
        total -= 1;
        return mix;
    }
    function make(uint256 a) internal pure returns (Record memory) { return Record(a, a + 1); }
    function series(uint256 first) internal pure returns (uint256[3] memory) { return [first, first + 10, first + 20]; }

    function internal_call_read() external returns (uint256) { total = 10; return mix(burn(), total); }
    function internal_read_call() external returns (uint256) { total = 10; return mix(total, burn()); }
    function internal_local_assignment() external pure returns (uint256) { uint256 x = 1; return mix(x, x = 7); }
    function internal_call_sub() external returns (uint256) { total = 10; return mix(burn(), total - 1); }
    function internal_sub_call() external returns (uint256) { total = 10; return mix(total - 1, burn()); }
    function internal_call_sub_call() external returns (uint256) { total = 10; return mix3(burn(), total - 1, burn()); }
    function internal_call_div() external returns (uint256) { total = 10; return mix(burn(), total / 2); }
    function internal_call_narrow() external returns (uint256) { small = 5; return mix(bump(), small + 1); }
    function internal_call_index() external returns (uint256) {
        total = 10;
        table = [uint256(10), 20, 30, 40];
        return mix(burn(), table[total - 7]);
    }
    function internal_call_conditional() external returns (uint256) {
        total = 10;
        return mix(burn(), total > 9 ? 1 : 2);
    }
    function internal_nested() external returns (uint256) { total = 10; return mix(mix(burn(), total - 1), burn()); }
    function internal_fail_fail() external pure returns (uint256) { return mix(fail(1), fail(2)); }
    function internal_fail_div() external returns (uint256) { total = 10; return mix(fail(1), total / zero); }
    function internal_div_fail() external returns (uint256) { total = 10; return mix(total / zero, fail(2)); }
    function internal_named_call_sub() external returns (uint256) { total = 10; return mix({b: burn(), a: total - 1}); }
    function internal_named_sub_call() external returns (uint256) { total = 10; return mix({b: total - 1, a: burn()}); }
    function internal_named_fail_fail() external pure returns (uint256) { return mix({b: fail(2), a: fail(1)}); }
    function internal_named_three() external returns (uint256) {
        total = 10;
        return mix3({c: burn(), a: total - 1, b: burn()});
    }

    function pointer_call_sub() external returns (uint256) {
        total = 10;
        function(uint256, uint256) internal pure returns (uint256) f = mix;
        return f(burn(), total - 1);
    }
    function pointer_read_call() external returns (uint256) {
        total = 10;
        function(uint256, uint256) internal pure returns (uint256) f = mix;
        return f(total, burn());
    }
    function pointer_expression_call_sub() external returns (uint256) { total = 10; return mixer()(burn(), total - 1); }
    function pointer_expression_fail() external returns (uint256) { total = 10; return mixer()(fail(1), total / zero); }

    function library_read_call() external returns (uint256) { total = 10; return Mixer.mix(total, burn()); }
    function library_call_sub() external returns (uint256) { total = 10; return Mixer.mix(burn(), total - 1); }
    function library_named_call_sub() external returns (uint256) {
        total = 10;
        return Mixer.mix({b: burn(), a: total - 1});
    }
    function library_fail_fail() external pure returns (uint256) { return Mixer.mix(fail(1), fail(2)); }
    function library_bound_call_sub() external returns (uint256) { total = 10; return burn().mix(total - 1); }
    function library_bound_sub_call() external returns (uint256) { total = 10; return (total - 1).mix(burn()); }
    function library_bound_named() external returns (uint256) { total = 10; return burn().mix({b: total - 1}); }
    function library_public_call_sub() external returns (uint256) {
        total = 10;
        return Mixer.mixPublic(burn(), total - 1);
    }
    function library_public_named_call_sub() external returns (uint256) {
        total = 10;
        return Mixer.mixPublic({b: burn(), a: total - 1});
    }
    function library_public_fail_fail() external pure returns (uint256) { return Mixer.mixPublic(fail(1), fail(2)); }

    function struct_read_call() external returns (uint256, uint256) {
        total = 10;
        Record memory r = Record(total, burn());
        return (r.a, r.b);
    }
    function struct_call_sub() external returns (uint256, uint256) {
        total = 10;
        Record memory r = Record(burn(), total - 1);
        return (r.a, r.b);
    }
    function struct_sub_call() external returns (uint256, uint256) {
        total = 10;
        Record memory r = Record(total - 1, burn());
        return (r.a, r.b);
    }
    function struct_named_call_sub() external returns (uint256, uint256) {
        total = 10;
        Record memory r = Record({b: burn(), a: total - 1});
        return (r.a, r.b);
    }
    function struct_nested() external returns (uint256, uint256, uint256) {
        total = 10;
        Outer memory o = Outer(Record(burn(), total - 1), burn());
        return (o.inner.a, o.inner.b, o.c);
    }
    function struct_to_storage() external returns (uint256, uint256) {
        total = 10;
        record = Record(burn(), total - 1);
        return (record.a, record.b);
    }
    function struct_fail_fail() external pure returns (uint256) { return Record(fail(1), fail(2)).a; }
    function struct_named_fail_fail() external pure returns (uint256) { return Record({b: fail(2), a: fail(1)}).a; }
    function struct_fail_div() external returns (uint256) { total = 10; return Record(fail(1), total / zero).a; }

    function new_array_call_sub() external returns (uint256, uint256) {
        total = 10;
        return (new uint256[](burn()).length, total - 1);
    }
    function new_array_sub_call() external returns (uint256, uint256) {
        total = 10;
        return (new uint256[](total - 1).length, burn());
    }
    function new_array_argument() external returns (uint256) {
        total = 10;
        return mix(new uint256[](burn()).length, total - 1);
    }
    function new_bytes_argument() external returns (uint256) {
        total = 10;
        return mix(total - 1, new bytes(burn()).length);
    }
    function new_array_fail_fail() external pure returns (uint256) {
        return mix(new uint256[](fail(1)).length, fail(2));
    }

    function member_of_call_argument() external returns (uint256) { total = 10; return mix(make(burn()).b, total - 1); }
    function member_of_call_times() external returns (uint256) {
        total = 10;
        return make(burn()).b * 100 + (total - 1);
    }
    function member_of_call_tuple() external returns (uint256, uint256) {
        total = 10;
        return (make(burn()).b, total - 1);
    }
    function element_of_call_next() external returns (uint256) {
        total = 10;
        cursor = 1;
        return series(burn())[next()];
    }
    function element_of_call_sub() external returns (uint256) { total = 3; return series(burn())[total - 1]; }
    function length_of_call_argument() external returns (uint256) {
        total = 10;
        return mix(series(burn()).length, total - 1);
    }
}
