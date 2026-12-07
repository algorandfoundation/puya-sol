#pragma once

#include "awst/Node.h"
#include "builder/types/TypeMapper.h"

#include <libsolidity/ast/ASTForward.h>
#include "builder/solc/SolcFwd.h"

#include <libsolutil/Numeric.h>

#include <map>
#include <string>
#include <vector>

namespace puyasol::builder
{

/// Transient state variables (`transient T x;`, EIP-1153) and Yul tload/tstore.
///
/// AVM: one box per non-zero transient word, key "t" ++ slot32 (absent reads
/// as zero). The index box "t" holds the call's tag (ExecutionContext::callTag)
/// ++ the word keys it created; every successful exit of a non-copy call
/// deletes them (finishProgram), and an index of another call fails closed.
/// Logical slots/offsets come from solc's transient layout; an algorand
/// address takes its whole word.
class TransientStorage
{
public:
	static constexpr unsigned SLOT_SIZE = 32; // bytes per slot (EVM word)

	struct TransientVar
	{
		solidity::u256 slot; // transient-namespace slot (independent from regular storage)
		unsigned byteOffset; // byte offset within the slot
		unsigned byteSize;   // width in bytes
		awst::WType const* wtype;
		// Canonical scalar facts for the shared word codec, including UDVTs.
		// Owned by the Solidity AST (lifetime = compilation).
		solidity::frontend::Type const* solType = nullptr;
	};

	/// Collect solc's transient declarations and packed layout.
	void collectVars(solidity::frontend::ContractDefinition const& _contract, TypeMapper& _typeMapper);

	/// The box key of transient word `_slot` (a biguint).
	static std::shared_ptr<awst::Expression> wordKey(std::shared_ptr<awst::Expression> _slot,
		awst::SourceLocation const& _loc);
	/// `__puyasol_t_read(key)`: the word (biguint), zero if absent.
	static std::shared_ptr<awst::Expression> readWord(TypeMapper& _types, std::shared_ptr<awst::Expression> _key,
		awst::SourceLocation const& _loc);
	/// `__puyasol_t_write(key, word)`.
	static std::shared_ptr<awst::Statement> writeWord(TypeMapper& _types, std::shared_ptr<awst::Expression> _key,
		std::shared_ptr<awst::Expression> _word, awst::SourceLocation const& _loc);
	/// A program that writes transient words (or runs a delegate copy that may)
	/// calls `__puyasol_t_clear()` before every successful exit.
	static void finishProgram(std::vector<std::shared_ptr<awst::RootNode>>& _roots, TypeMapper& _types);
	/// --reentrant-calls: before a call-out the call's index exists, so its re-entry frames
	/// (ExecutionContext::callTag) take their tag from it.
	static std::shared_ptr<awst::Statement> openIndex(TypeMapper& _types, awst::SourceLocation const& _loc);

	/// True if the contract has any transient variables.
	bool hasTransientVars() const { return !m_vars.empty(); }

	/// True iff _var is a tracked transient state variable.
	bool isTransient(solidity::frontend::VariableDeclaration const& _var) const;

	/// Variable layout by AST declaration id, or nullptr.
	TransientVar const* getVarInfoById(int64_t _declId) const;

	/// Read expression for a transient variable: extract + type coercion.
	/// Declaration identity is required because inherited contracts may contain
	/// distinct transient variables with the same source name.
	std::shared_ptr<awst::Expression> buildRead(
		solidity::frontend::VariableDeclaration const& _var,
		awst::SourceLocation const& _loc) const;

	/// Write statement for a transient variable (truncates to declared byte width).
	std::shared_ptr<awst::Statement> buildWrite(
		solidity::frontend::VariableDeclaration const& _var,
		std::shared_ptr<awst::Expression> _value,
		awst::SourceLocation const& _loc) const;

private:
	TypeMapper* m_types = nullptr;
	std::vector<TransientVar> m_vars;
	std::map<int64_t, size_t> m_varById;
};

} // namespace puyasol::builder
