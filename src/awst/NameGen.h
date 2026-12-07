#pragma once

/// @file NameGen.h
/// Deterministic counters for generated AWST names (temps, subroutines, labels, ids).
///
/// One thread_local counter per key (`"ModifierChainBuilder.returnOutput"`), cleared when a
/// compilation session begins and when each program begins, so a program's generated names
/// (`~mod_return_3`, `__evm_dec_4`) depend only on its own content, never on what compiled
/// before it. `Scope` gives a nested build its own counters and restores the caller's.
///
/// `next(key)` returns the counter's value, then increments it: ids start at 0 (`_offset` 1 in
/// `name` / `local`, or `next(key) + 1`, starts them at 1). The key names the counter and is not
/// part of the name: `local(prefix, key)` is a marked local (`~`, the prefix without its leading
/// underscores, the id), `name(prefix, key)` any other name (the prefix, the id).

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace puyasol::awst
{

/// Generated local names carry this marker, which no Solidity or Yul identifier can contain (Yul allows `.`; Puya
/// uses `%`, `#` and `@` in its own names). A user's parameter, local or Yul variable can therefore never be the
/// name of a temp the lowering creates, whatever it is called.
inline constexpr char kGeneratedMark = '~';

/// The generated local name for `_base`: the marker, then `_base` without its leading underscores
/// (`"__checked_"` -> `"~checked_"`). Idempotent.
inline std::string generatedName(std::string_view _base)
{
	if (_base.find(kGeneratedMark) != std::string_view::npos) return std::string(_base);
	auto const start = _base.find_first_not_of('_');
	return std::string(1, kGeneratedMark) + std::string(start == std::string_view::npos ? std::string_view{} : _base.substr(start));
}

class NameGen
{
public:
	/// Isolate a nested/reused compiler invocation and restore its caller's
	/// naming context even if lowering throws. Counters never cross threads.
	class Scope
	{
	public:
		Scope(): previous(std::exchange(counters(), {})) {}
		~Scope() { counters() = std::move(previous); }
		Scope(Scope const&) = delete;
		Scope& operator=(Scope const&) = delete;
	private:
		std::unordered_map<std::string, int> previous;
	};
	/// `_prefix` followed by the next value of counter `_key` (plus `_offset`):
	/// the one shape every generated temp and subroutine name takes.
	static std::string name(std::string _prefix, std::string const& _key, int _offset = 0)
	{
		return _prefix + std::to_string(next(_key) + _offset);
	}
	/// A generated LOCAL: name() under the marker (generatedName). Subroutine, block and other non-local names use
	/// name(): they are not in a function's variable namespace, and TEAL labels take no marker.
	static std::string local(std::string_view _prefix, std::string const& _key, int _offset = 0)
	{
		return generatedName(_prefix) + std::to_string(next(_key) + _offset);
	}
	/// The value of counter `_key`, then increment. Thread-local state.
	static int next(std::string const& _key)
	{
		return counters()[_key]++;
	}

	/// A number no other generated local has (awst::Local): the identity its references carry beside the name.
	/// Never reset and not part of any name, so it changes no output.
	static unsigned long long nextIdentity()
	{
		thread_local unsigned long long s_identity = 0;
		return ++s_identity;
	}

	/// Clear every counter (CompilationSession::begin and beginProgram), so a program's
	/// generated names are independent of what compiled before it.
	static void resetAll()
	{
		counters().clear();
	}

private:
	static std::unordered_map<std::string, int>& counters()
	{
		thread_local std::unordered_map<std::string, int> s_counters;
		return s_counters;
	}
};

} // namespace puyasol::awst
