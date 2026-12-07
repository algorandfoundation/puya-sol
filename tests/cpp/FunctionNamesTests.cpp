#include "builder/solc/FunctionNames.h"

#include <libsolidity/interface/CompilerStack.h>

#include <iostream>

int main()
{
	using namespace solidity::frontend;
	using namespace puyasol::builder;
	CompilerStack compiler;
	compiler.setSources({{"identity.sol", R"(
		function freeFunction() pure returns (uint) { return 1; }
		library L { function f() internal pure returns (uint) { return 2; } }
		abstract contract A { function absent() internal virtual; }
		contract C {
			constructor() {}
			function f() internal pure returns (uint) { return 3; }
			function g() private pure returns (uint) { return 4; }
			function entry() public pure returns (uint) { return f() + g(); }
			function over(uint8 a, address b) external pure returns (uint) { return a + uint160(b); }
			function over(bytes4 a, bool b, int64 c) external pure returns (uint) { return b ? uint32(a) : uint64(c); }
		}
	)"}});
	if (!compiler.parseAndAnalyze()) return 1;
	bool ok = true;
	auto check = [&](FunctionDefinition const& function, bool freeOrLibrary) {
		bool const named = function.name() != "entry" && function.name() != "absent" && function.name() != "over"
			&& !function.isConstructor();
		auto symbol = functionSymbol(function);
		ok &= isFreeOrLibraryFunction(function) == freeOrLibrary && symbol.has_value() == named;
		if (symbol) ok &= *symbol == "__solfn_" + std::to_string(function.id());
		// A method is named by its symbol when internal or private, else by its source name, with the
		// parameter tags when overloaded.
		if (function.name() == "f" || function.name() == "g")
			ok &= methodName(function, false) == *symbol && methodName(function, true) == *symbol;
		if (function.name() == "entry")
			ok &= methodName(function, false) == "entry" && methodName(function, true) == "entry()"
				&& overloadedName(function, false) == "entry";
		if (function.name() == "over")
			ok &= methodName(function, false) == "over"
				&& methodName(function, true) == (function.parameters().size() == 2 ? "over(u8,addr)" : "over(b4,b,i64)");
	};
	for (auto const& node: compiler.ast("identity.sol").nodes())
		if (auto const* function = dynamic_cast<FunctionDefinition const*>(node.get()))
			check(*function, true);
		else if (auto const* contract = dynamic_cast<ContractDefinition const*>(node.get()))
			for (auto const* function: contract->definedFunctions()) check(*function, contract->isLibrary());
	if (!ok) std::cerr << "solc declaration-derived function name mismatch\n";
	return ok ? 0 : 1;
}
