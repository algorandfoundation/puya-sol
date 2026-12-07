#pragma once

/// @file PostPasses.h
/// The passes over a finished program. Each takes the AWST roots and changes them in place.

#include "awst/Node.h"

#include <memory>
#include <vector>

namespace puyasol::builder
{

/// Rewrite the program's storage word calls in place (before root
/// qualification). A no-op when the program has no page helpers.
void specializeStorageWordAccess(std::vector<std::shared_ptr<awst::RootNode>>& _roots);

void cacheStorageWords(std::vector<std::shared_ptr<awst::RootNode>>& _roots);

} // namespace puyasol::builder
