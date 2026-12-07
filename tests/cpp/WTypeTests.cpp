#include "awst/WType.h"
#include "awst/AWSTSerializer.h"
#include "builder/storage/StoragePlace.hpp"
#include "builder/avm/EvmFeaturePolicy.h"

#include <iostream>
#include <string>

namespace
{

bool require(bool _condition, std::string const& _message)
{
	if (_condition)
		return true;
	std::cerr << _message << '\n';
	return false;
}

} // namespace

int main()
{
	using namespace puyasol::awst;
	ARC4UIntN uint128a(128);
	ARC4UIntN uint128b(128);
	ARC4UIntN uint256(256);
	ARC4StaticArray arrayA(&uint128a, 4);
	ARC4StaticArray arrayB(&uint128b, 4);
	ARC4StaticArray differentLength(&uint128b, 5);
	ARC4StaticArray differentElement(&uint256, 4);
	ARC4Struct structA("S", {{"values", &arrayA}}, false);
	ARC4Struct structB("S", {{"values", &arrayB}}, false);
	ARC4Struct differentField("S", {{"other", &arrayB}}, false);

	bool ok = true;
	WTuple mutableTuple({&arrayA}), immutableTuple({&uint128a}), emptyTuple({});
	ARC4Tuple mutableArc4Tuple({&arrayA}), immutableArc4Tuple({&uint128a}), emptyArc4Tuple({});
	ARC4Struct frozenMutable("Frozen", {{"values", &mutableArc4Tuple}}, true);
	ARC4Struct frozenImmutable("Frozen", {{"value", &immutableArc4Tuple}}, true);
	ok &= require(!mutableTuple.immutable() && !mutableArc4Tuple.immutable()
		&& !frozenMutable.immutable(), "tuple/struct ignored mutable descendants");
	ok &= require(immutableTuple.immutable() && immutableArc4Tuple.immutable()
		&& emptyTuple.immutable() && emptyArc4Tuple.immutable() && frozenImmutable.immutable(),
		"immutable tuple/struct differs from Puya's element-derived rule");
	NameGen::resetAll();
	int first = nextSingleEvalId();
	{
		NameGen::Scope nested;
		ok &= require(nextSingleEvalId() == first, "nested naming context did not start deterministically");
	}
	ok &= require(nextSingleEvalId() == first + 1, "nested naming context was not restored");
	ok &= require(&arrayA != &arrayB && structurallyEquivalent(&arrayA, &arrayB),
		"equivalent non-interned arrays were not recognized");
	ok &= require(structurallyEquivalent(&structA, &structB),
		"equivalent nested structs were not recognized");
	ok &= require(!structurallyEquivalent(&arrayA, &differentLength),
		"array length mismatch was ignored");
	ok &= require(!structurallyEquivalent(&arrayA, &differentElement),
		"array element mismatch was ignored");
	ok &= require(!structurallyEquivalent(&structA, &differentField),
		"struct field mismatch was ignored");
	ok &= require(!structurallyEquivalent(&arrayA, nullptr),
		"null type was treated as equivalent");
	{
		// The comparison decides what comparing the serialized forms decides, for every pair of a set that varies
		// one field of each kind at a time.
		BytesWType unsized, sized32(32), sameSized32(32), sized20(20);
		ARC4UIntN word64(64), sameWord64(64), signed64(64, "int64"), word8(8);
		ARC4UFixedNxM fixed(64, 2), sameFixed(64, 2), otherScale(64, 3);
		ARC4Tuple arc4Pair({&word64, &signed64}), sameArc4Pair({&sameWord64, &signed64}), swapped({&signed64, &word64});
		ARC4DynamicArray dynamic(&word64), sameDynamic(&sameWord64), aliased(&word64, "aliased"), ofBytes(&word8);
		ARC4StaticArray four(&word64, 4), sameFour(&sameWord64, 4), five(&word64, 5);
		ARC4Struct frozen("P", {{"a", &word64}}, true), sameFrozen("P", {{"a", &sameWord64}}, true),
			thawed("P", {{"a", &word64}}, false), renamedField("P", {{"b", &word64}}, true),
			renamed("Q", {{"a", &word64}}, true);
		WTuple tuple({WType::uint64Type(), &sized32}), sameTuple({WType::uint64Type(), &sameSized32}),
			named({WType::uint64Type(), &sized32}, std::vector<std::string>{"x", "y"}),
			otherNames({WType::uint64Type(), &sized32}, std::vector<std::string>{"x", "z"}),
			titled({WType::uint64Type(), &sized32}, std::nullopt, "pair"), noItems({}),
			noItemsNoNames({}, std::vector<std::string>{});
		WInnerTransactionFields anyFields, paymentFields(1);
		WInnerTransaction anyTransaction, payment(1), applicationCall(6);
		std::vector<WType const*> const types{WType::voidType(), WType::boolType(), WType::arc4BoolType(),
			WType::uint64Type(), WType::accountType(), WType::bytesType(), &unsized, &sized32, &sameSized32, &sized20,
			&word64, &sameWord64, &signed64, &word8, &fixed, &sameFixed, &otherScale, &arc4Pair, &sameArc4Pair,
			&swapped, &dynamic, &sameDynamic, &aliased, &ofBytes, &four, &sameFour, &five, &frozen, &sameFrozen,
			&thawed, &renamedField, &renamed, &tuple, &sameTuple, &named, &otherNames, &titled, &noItems,
			&noItemsNoNames, &anyFields, &paymentFields, WType::innerTransactionFieldsType(1), &anyTransaction,
			&payment, &applicationCall, WType::innerTransactionType(1), nullptr};
		for (auto const* lhs: types)
			for (auto const* rhs: types)
				ok &= require(structurallyEquivalent(lhs, rhs) == (serializeWType(lhs) == serializeWType(rhs)),
					"type equality disagrees with the serialized form for " + (lhs ? lhs->name() : "null") + " and "
						+ (rhs ? rhs->name() : "null"));
	}

	// Address-preserving wrappers over an app-global state cell.
	auto cell = makeAppStateExpression(makeUtf8BytesConstant("root", {}, WType::stateKeyType()),
		&arrayA, {});
	auto read = makeStateGet(cell, makeBytesConstant({}, {}), &arrayA, {});

	using puyasol::builder::StoragePlace;
	auto index = makeIndexExpression(cell, makeIntegerConstant(0, {}), &uint128a, {});
	auto decoded = makeARC4Decode(index, WType::biguintType(), {});
	ok &= require(StoragePlace::projectionBase(decoded) == index
		&& StoragePlace::projectionBase(index) == cell
		&& StoragePlace::projectionBase(read) == cell,
		"storage projection traversal lost an address-preserving wrapper");
	ok &= require(!StoragePlace::projectionBase(makeVarExpression("local", &arrayA, {})),
		"a materialized local was mistaken for a projection");

	return ok ? 0 : 1;
}
