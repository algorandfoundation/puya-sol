#pragma once

#include "builder/storage/slot/EvmSlotLowering.h"
#include <optional>
#include <variant>

namespace puyasol::builder
{

/// An already-evaluated assignment destination. Address/key/index evaluation
/// belongs to construction; reads and writes never lower the Solidity AST again.
/// Values use the solc type's native carrier, not the storage encoding.
class ResolvedLValue
{
public:
	using Expr = std::shared_ptr<awst::Expression>;
	/// Source-only classification: no operands run until construction. Retains
	/// the destination kind so RHS-first assignment need not walk the LHS twice.
	class Resolution
	{
	public:
		Resolution() = default;
		bool isAddressed() const { return !std::holds_alternative<std::monostate>(m_kind); }
		bool isMemory() const { return std::holds_alternative<Arena>(m_kind); }
	private:
		friend class ResolvedLValue;
		struct Slot {};
		struct Arena {};
		using Kind = std::variant<std::monostate, solidity::frontend::VariableDeclaration const*, Slot, Arena>;
		explicit Resolution(Kind kind): m_kind(std::move(kind)) {}
		Kind m_kind;
	};
	static Resolution classify(ContractContext& _ctx,
		solidity::frontend::Expression const& _source, bool _alreadyBuilt = false);

	ResolvedLValue(ContractContext& _ctx,
		solidity::frontend::Expression const& _source,
		awst::SourceLocation const& _loc, Expr _built = nullptr);
	/// `_deferredWrite`: a tuple component, stored after later components resolve, checks a bytes index now (the
	/// read and write helpers check it again; that is enough for any other destination).
	ResolvedLValue(ContractContext& _ctx,
		solidity::frontend::Expression const& _source,
		awst::SourceLocation const& _loc, Resolution _resolution, Expr _built = nullptr, bool _deferredWrite = false);

	Expr read();
	/// Store a native value now and return the assigned scalar/value, or the
	/// destination slot handle for a storage-reference assignment result.
	/// `_source`: the expression the value was built from, when the caller has it (the bound of a value that is
	/// copied into a part of a memory object is checked against it).
	Expr write(Expr _value, solidity::frontend::Expression const* _source = nullptr);
	/// Rebind a memory member/element's pointer, preserving the source identity.
	Expr writeMemoryReference(Expr _offset);
	bool isMemoryReference() const;
	/// The word address of a whole storage destination (no byte index).
	std::optional<EvmSlotLowering::Addr> storageAddress() const;
	void clear();

private:
	struct Target { Expr value; };
	struct Slot { EvmSlotLowering::Addr address; Expr byteIndex; };
	struct Arena { Expr offset; bool packedByte = false; bool referenceSlot = false; };
	struct Transient { solidity::frontend::VariableDeclaration const* declaration; };
	struct AssemblyWord { solidity::frontend::VariableDeclaration const* declaration; };
	std::variant<Target, Slot, Arena, Transient, AssemblyWord> m_destination;
	Expr target() const;
	void writeTarget(Expr _target, Expr _value);
	Expr pin(Expr _value);

	ContractContext& m_ctx;
	solidity::frontend::Type const* m_type;
	awst::WType const* m_native;
	awst::SourceLocation m_loc;
};

} // namespace puyasol::builder
