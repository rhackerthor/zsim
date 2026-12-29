//===- Interpreter.h - Levelized circuit graph interpreter ------*- C++ -*-===//
//
/// \file
/// Evaluates a flattened CircuitGraph in topological order.
//
//===----------------------------------------------------------------------===//

#ifndef ZSIM_INTERPRETER_H
#define ZSIM_INTERPRETER_H

#include "zsim/CircuitGraph.h"

#include "llvm/ADT/StringRef.h"
#include "llvm/Support/Error.h"
#include "llvm/Support/raw_ostream.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace zsim {

/// Evaluates a flattened CircuitGraph in topological order.
class Interpreter {
public:
  /// Construct and validate an Interpreter for \p g.
  ///
  /// \returns The initialized Interpreter, or an error if any port or register
  /// binding is invalid.
  static llvm::Expected<Interpreter> create(CircuitGraph g);

  /// Clear all node values, load constant/register initial values, and sample
  /// initial clock levels to avoid spurious power-on edges.
  ///
  /// \returns An error if initial combinational evaluation fails.
  llvm::Error resetState();

  /// Look up the PortId for top-level input \p name.
  ///
  /// \returns The PortId, or an error if \p name does not exist.
  llvm::Expected<PortId> findInput(llvm::StringRef name) const;

  /// Look up the PortId for top-level output \p name.
  ///
  /// \returns The PortId, or an error if \p name does not exist.
  llvm::Expected<PortId> findOutput(llvm::StringRef name) const;

  /// Drive top-level input \p id in O(1), masked to its bit width.
  void setInput(PortId id, uint64_t val) {
    NodeId node = graph.inputs[id].node;
    values[node] = val & widthMask(graph.nodes[node].width);
  }

  /// Drive a top-level input port by name, masked to its bit width.
  ///
  /// \returns An error if \p port does not exist.
  llvm::Error setInput(llvm::StringRef port, uint64_t val);

  /// Read top-level output \p id in O(1).
  ///
  /// \returns The current masked output value.
  uint64_t getOutput(PortId id) const { return values[graph.outputs[id].node]; }

  /// Read the current value of a top-level output port by name.
  ///
  /// \returns The port value, or an error if \p port does not exist.
  llvm::Expected<uint64_t> getOutput(llvm::StringRef port) const;

  /// Access the underlying flattened CircuitGraph.
  ///
  /// \returns A const reference to the CircuitGraph.
  const CircuitGraph &getGraph() const { return graph; }

  /// Read the current value of an internal node by NodeId.
  ///
  /// \returns The node value.
  uint64_t getNodeValue(NodeId id) const { return values[id]; }

  /// Evaluate combinational nodes once in topological order.
  ///
  /// \returns An error if an unimplemented OpKind is encountered.
  llvm::Error evalComb();

  /// Evaluate combinational logic and sequential state to convergence.
  ///
  /// Uses two-phase register sampling/commit and iterates to settle derived
  /// clocks and asynchronous resets.
  ///
  /// \returns An error if combinational evaluation fails or fails to converge.
  llvm::Error eval();

  /// Advance a single-clock circuit by one cycle (clk 0 -> eval -> clk 1 ->
  /// eval).
  ///
  /// \returns An error if \p clkPort does not exist or evaluation fails.
  llvm::Error stepCycle(llvm::StringRef clkPort);

  /// Print graph summary and topological evaluation order.
  void dumpGraph(llvm::raw_ostream &os) const;

private:
  explicit Interpreter(CircuitGraph g);

  CircuitGraph graph;
  std::vector<uint64_t> values;
  std::vector<uint8_t> prevClks;
  std::vector<uint64_t> nextRegValues;
  std::unordered_map<std::string, PortId> inputNameToPort;
  std::unordered_map<std::string, PortId> outputNameToPort;
};

} // namespace zsim

#endif // ZSIM_INTERPRETER_H
