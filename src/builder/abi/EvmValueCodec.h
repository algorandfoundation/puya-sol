#pragma once

#include <set>
#include <string>

#include "awst/Node.h"

#include "builder/solc/SolcFwd.h"
#include "builder/types/SolIntType.h"

#include <functional>
#include <memory>
#include <vector>

namespace puyasol::builder
{
class TypeMapper;

/// Strip arbitrarily nested user-defined value types.  All EVM wire and
/// memory layout decisions are properties of the underlying type.
solidity::frontend::Type const* underlyingType(
	solidity::frontend::Type const* type);

/// The encoding of `type`, keying every shared codec helper (ABI encode/decode,
/// memory read/write): equal keys mean equal ABI and memory bytes. Structs spell
/// their member layouts, not their names or data location (recursive structs
/// keep their identifier); bytes/string, address/contract and enums of one size
/// share a key; other leaves keep their solc identifier.
std::string layoutKey(solidity::frontend::Type const* type, std::set<int64_t> visiting = {});

/// True for a value represented by one EVM word.  Aggregate recursion lives
/// in the ABI and memory source adapters; this is their common leaf predicate.
bool isWordType(solidity::frontend::Type const* type);

/// Complete ARC4 element bytes equal an EVM word only for 256-bit integers
/// and bytes32. Other 32-byte carriers (notably native addresses) need cleanup.
bool isByteIdenticalEvmWord(solidity::frontend::Type const* type);

/// A calldata type whose lazy (solc) and eager decodes differ: it holds a leaf
/// with a validator (bool, uintN/intN below 256, address, bytesN below 32, enum,
/// external function) or a dynamically encoded component below the top level.
bool lazyCalldataObservable(solidity::frontend::Type const* type, bool nested = false);

/// What a word's bytes OUTSIDE the value's own width mean at this read site.
///
/// The two callers want opposite things and solc agrees with both. Decoding
/// ABI input is a trust boundary, and solc's via-IR decoder emits
/// `validator_revert_t_*` there. Reading a value back out of MEMORY is not:
/// solc emits `cleanup_t_*`, a mask, because a program may legally have
/// dirtied those bytes through inline assembly. Validating a memory read would
/// make `uint8[1] memory m; assembly { mstore(m, 257) } m[0]` revert where the
/// EVM yields 0x01, and every `bytes memory` element read revert as soon as a
/// non-zero byte followed it in the array.
///
/// Enums are validated under BOTH policies, matching solc: `cleanup_t_enum` is
/// `validator_assert_t_enum`, because an out-of-range enum is a Panic even on
/// a plain read.
enum class PaddingPolicy
{
	Validate,   ///< revert unless the surrounding bytes are canonical padding
	Clean,      ///< discard them (mask / zero-extend / sign-extend)
};

/// How a word holds an address. ABI words (abi.*, events, EVM calldata)
/// hold EVM's 160 bits. In the ARC4 profile an address is a 32-byte account,
/// and typed memory words hold all of it (Account). Account words also keep
/// both selectors of an --evm-selectors external function pointer
/// (address[20] ++ solidity[4] ++ route[4]); ABI words carry only the first.
enum class AddressWord { Evm, Account };

/// Decode one 32-byte EVM word to puya-sol's native value representation.
/// Canonical bool and enum checks are appended to `out`. Account words are
/// only cleaned (PaddingPolicy::Clean).
std::shared_ptr<awst::Expression> valueFromEvmWord(
	TypeMapper& typeMapper,
	solidity::frontend::Type const* solType,
	std::shared_ptr<awst::Expression> word,
	awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out,
	PaddingPolicy padding,
	AddressWord addresses = AddressWord::Evm);

/// The account an EVM address word holds, its 12 padding bytes asserted zero (solc's validator).
std::shared_ptr<awst::Expression> checkedWordToAccount(std::shared_ptr<awst::Expression> word,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out);

/// The uint64 a 32-byte word holds (an offset or a length), its 24 high bytes asserted zero, else `message`.
std::shared_ptr<awst::Expression> checkedWordToUInt64(std::shared_ptr<awst::Expression> word, std::string message,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out);

/// Convert a native or ARC4-backed scalar value to its canonical 32-byte EVM
/// word.  bytesN values are left-aligned; signed integers are sign-extended.
std::shared_ptr<awst::Expression> valueToEvmWord(
	TypeMapper& typeMapper,
	solidity::frontend::Type const* solType,
	std::shared_ptr<awst::Expression> value,
	awst::SourceLocation const& loc,
	AddressWord addresses = AddressWord::Evm);

/// Convert a decoded native value to the ARC4 type used inside an ARC4
/// aggregate.  bytes/string are framed directly as uint16-length + payload,
/// avoiding backend-specific encode special cases.
std::shared_ptr<awst::Expression> valueToArc4(
	solidity::frontend::Type const* solType,
	std::shared_ptr<awst::Expression> value,
	awst::WType const* arc4Type,
	awst::SourceLocation const& loc);

/// Native value of one source element: (elements base, its position, out).
using ArrayElementReader = std::function<std::shared_ptr<awst::Expression>(std::shared_ptr<awst::Expression>,
	std::shared_ptr<awst::Expression>, std::vector<std::shared_ptr<awst::Statement>>&)>;

/// ARC4 value of `array` from `count` source elements `stride` bytes apart
/// from `base`, which the caller evaluates once (a one- or two-element fixed
/// array ignores `count`). Null when an element is.
std::shared_ptr<awst::Expression> buildArc4Array(TypeMapper& types, solidity::frontend::ArrayType const* array,
	std::shared_ptr<awst::Expression> count, std::shared_ptr<awst::Expression> base, uint64_t stride,
	ArrayElementReader const& element, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out);

/// Inverse of valueToArc4 for scalar/reference leaves.  Aggregate ARC4 values
/// already are the compiler's native representation and pass through.
std::shared_ptr<awst::Expression> valueFromArc4(
	TypeMapper& typeMapper,
	solidity::frontend::Type const* solType,
	std::shared_ptr<awst::Expression> value,
	awst::SourceLocation const& loc);

/// Every type has an ABI form (solc's `interfaceType`): what the canonical codec encodes and decodes.
/// An internal function pointer has none, alone or inside an aggregate.
bool canRoundTripEvmAbi(std::vector<solidity::frontend::Type const*> const& types);

/// `value`, the results of `types` (one: not a tuple), the whole Yul word (a biguint) where `from` says, with the
/// whole word where `to` says: a word becomes the value solc's use of it cleans it to, a value becomes its word. A
/// position past the end of `from` or `to` is not a word.
std::shared_ptr<awst::Expression> convertAssemblyWords(TypeMapper& typeMapper,
	std::vector<solidity::frontend::Type const*> const& types, std::vector<bool> const& from,
	std::vector<bool> const& to, std::shared_ptr<awst::Expression> value, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out);

} // namespace puyasol::builder
