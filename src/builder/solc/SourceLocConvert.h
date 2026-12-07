#pragma once

/// @file SourceLocConvert.h
/// Central solc→AWST source-location conversion. Solc locations are BYTE
/// OFFSETS into a CharStream; puya's SourceLocation is one-based line data
/// (it slices source lines for diagnostics). CompilationSession registers
/// each compiled unit's CharStream after analysis; conversion resolves the
/// node's own source unit (imports included) and translates offsets to
/// one-based lines. A location names its source by solc's source unit name
/// (`src/Token.sol`), as solc's diagnostics do: the AWST does not depend on
/// where the project is checked out or the compiler installed.

#include "SourceLocation.h"

#include <liblangutil/SourceLocation.h>

#include <string>
#include <map>

namespace solidity::langutil
{
class CharStream;
}

namespace puyasol::builder
{

class SourceMap
{
public:
	/// Register a compiled source unit's CharStream. CompilerStack owns it and
	/// must outlive this build session. `_file`: the unit is a file the reader
	/// resolved; a source that is none has line facts and no name.
	void registerCharStream(
		std::string const& _sourceUnit,
		solidity::langutil::CharStream const* _charStream,
		bool _file);

	void clear() { m_streams.clear(); }

	/// Convert a solc byte-offset location to a one-based AWST line range.
	/// `_fallbackUnit`: the source unit of a location that names none.
	awst::SourceLocation toAwstLoc(
		std::string const& _fallbackUnit,
		solidity::langutil::SourceLocation const& _sourceLocation) const;

	/// Offset-pair variant for call sites without a full solc location.
	awst::SourceLocation toAwstLoc(
		std::string const& _fallbackUnit, int _start, int _end) const;

private:
	struct Source
	{
		std::string file;
		solidity::langutil::CharStream const* stream;
		mutable std::map<std::pair<int, int>, awst::SourceLocation> locations;
	};
	std::map<std::string, Source> m_streams;
};

} // namespace puyasol::builder
