#pragma once

#include "awst/Node.h"

namespace puyasol::builder
{
struct TargetProfile;
class TypeMapper;

/// The AVM contract-address namespace, independent of call/metadata policy.
/// Zero denotes an unresolvable address, never AVM's reference-zero alias.
class ApplicationTarget
{
public:
	using Expr = std::shared_ptr<awst::Expression>;
	static Expr canonicalId(Expr address, awst::SourceLocation const& loc);
	/// The application id an address names (0: none), through the program's
	/// shared `__puyasol_app_of` helper; `address(this)` folds to the app id.
	static Expr resolve(TypeMapper& types, Expr address, awst::SourceLocation const& loc);
	/// Validate before storing an address in the compact function-pointer form.
	/// The zero pointer is a valid value, but requireApplication rejects its call.
	static Expr pointerId(TargetProfile const& profile, Expr address, awst::SourceLocation const& loc);
	/// The address of a compact identity: bzero24 ++ id, as `address(this)`.
	static Expr pointerAddress(Expr id, awst::SourceLocation const& loc);
	/// The AVM account a Solidity address (account or bytes) names, for payments and account reads alike: an
	/// application's address is its escrow, asserting the app exists (`anyApp`: its derived account, whether or
	/// not it exists); any other address is the account identityAccount gives (xchain: A(E) for a 160-bit
	/// identity).
	static Expr account(TypeMapper const& types, Expr address, std::string comment, awst::SourceLocation const& loc,
		bool anyApp = false);
	static Expr requireApplication(Expr id, awst::SourceLocation const& loc);
	/// Assert that the transaction sender is the application's creator.
	static std::shared_ptr<awst::Statement> requireCreator(std::string message, awst::SourceLocation const& loc);
	/// The escrow account of a nonzero application id; asserts the application exists.
	static Expr escrow(Expr id, std::string comment, awst::SourceLocation const& loc);
	/// The escrow of an application id `exists` has confirmed: no further check.
	static Expr existingEscrow(Expr id, awst::SourceLocation const& loc);
	/// Whether the application id (evaluated twice) names an existing application.
	static Expr exists(Expr id, awst::SourceLocation const& loc);
	/// The account of an application id, whether or not the application exists:
	/// sha512_256("appID" ++ id).
	static Expr derivedAccount(Expr id, awst::SourceLocation const& loc);
};
} // namespace puyasol::builder
