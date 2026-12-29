//===- MLIRParser.h - CIRCT hw/comb/seq MLIR parser -------------*- C++ -*-===//
//
/// \file
/// Parses CIRCT hw/comb/seq MLIR into a flattened CircuitGraph.
//
//===----------------------------------------------------------------------===//

#ifndef ZSIM_MLIRPARSER_H
#define ZSIM_MLIRPARSER_H

#include "zsim/CircuitGraph.h"

#include "llvm/Support/Error.h"

#include <string>

namespace zsim {

/// Parse the first hw.module in \p path into a topologically sorted
/// CircuitGraph.
///
/// \returns The parsed CircuitGraph, or an error on unsupported IR, widths
/// exceeding 64 bits, or combinational loops.
llvm::Expected<CircuitGraph> parseHwMlir(const std::string &path);

} // namespace zsim

#endif // ZSIM_MLIRPARSER_H
