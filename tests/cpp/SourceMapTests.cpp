#include "builder/solc/SourceLocConvert.h"
#include <liblangutil/CharStream.h>

#include <iostream>
#include <memory>
#include <chrono>

int main()
{
	using namespace solidity::langutil;
	puyasol::builder::SourceMap map;
	CharStream main("first\nsecond\n", "main.sol");
	CharStream imported("a\xc3\xa9z\n\nlast\n", "library.sol");
	// A location names its source by the source unit name; a unit outside the base path is named by its path.
	map.registerCharStream("main.sol", &main, true);
	map.registerCharStream("library.sol", &imported, true);
	map.registerCharStream("/elsewhere/library.sol", &imported, true);
	int failures = 0;
	auto check = [&](bool ok, char const* message) {
		if (!ok) { std::cerr << message << '\n'; ++failures; }
	};
	auto location = [&](int start, int end, std::string name = "library.sol") {
		return map.toAwstLoc("main.sol", SourceLocation{start, end,
			std::make_shared<std::string const>(std::move(name))});
	};
	auto span = location(0, 4);
	check(span.file == "library.sol" && span.line == 1 && span.endLine == 1,
		"import must use its owning source");
	check(span.column == 0 && span.endColumn == 3, "UTF-8 byte offsets to character columns");
	span = location(3, 4);
	check(span.column == 2 && span.endColumn == 3, "column following multi-byte character");
	span = location(0, 5);
	check(span.endLine == 1 && span.endColumn == 4, "exclusive end at newline");
	span = location(5, 5);
	check(span.line == 2 && span.column == 0 && !span.endColumn, "empty line span");
	span = location(6, 10);
	check(span.line == 3 && span.endLine == 3 && span.endColumn == 4, "last line");
	span = map.toAwstLoc("/elsewhere/library.sol", 6, 10);
	check(span.file == "/elsewhere/library.sol" && span.line == 3, "a unit named by its path");
	for (auto unknown: {location(-1, -1), location(0, 100), location(0, 4, "missing.sol")})
		check(unknown.file.empty() && unknown.line == 1 && !unknown.column,
			"unknown spans must not borrow another source or fabricate lines");
	map.registerCharStream("virtual.sol", &imported, false);
	span = location(6, 10, "virtual.sol");
	check(span.file.empty() && span.line == 3, "a source that is no file retains line facts without a name");
	map.clear();
	check(location(0, 4).file.empty(), "reset forgets prior source identities");
	CharStream replacement("\nx", "library.sol");
	map.registerCharStream("library.sol", &imported, true);
	check(location(1, 2).line == 1, "initial registered stream");
	map.registerCharStream("library.sol", &replacement, true);
	span = location(1, 2);
	check(span.file == "library.sol" && span.line == 2 && span.column == 0,
		"re-registering a source must invalidate converted locations");
	CharStream unicode("\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80\r\nz", "unicode.sol");
	map.registerCharStream("unicode.sol", &unicode, true);
	span = location(2, 9, "unicode.sol");
	check(span.column == 1 && span.endColumn == 3, "three/four-byte UTF-8 endpoints");
	span = location(11, 12, "unicode.sol");
	check(span.line == 2 && span.column == 0 && span.endColumn == 1, "CRLF source columns");
	CharStream large(std::string(32768, 'x') + "f\n", "large.sol");
	map.registerCharStream("large.sol", &large, true);
	auto start = std::chrono::steady_clock::now();
	int checksum = 0;
	for (int i = 0; i < 10000; ++i)
		checksum += map.toAwstLoc("large.sol", 32768, 32769).endColumn.value_or(0);
	check(checksum == 327690000, "repeated source conversion changed columns");
	std::cout << "repeated location queries (us): "
		<< std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count()
		<< '\n';
	return failures ? 1 : 0;
}
