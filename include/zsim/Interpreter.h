//===- Interpreter.h - Levelized circuit graph interpreter ------*- C++ -*-===//
//
// Evaluates a flattened CircuitGraph in topological order.
//
//===----------------------------------------------------------------------===//

#ifndef ZSIM_INTERPRETER_H
#define ZSIM_INTERPRETER_H

#include "zsim/CircuitGraph.h"

#include "llvm/Support/Error.h"
#include "llvm/Support/raw_ostream.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace zsim {

/// Evaluates a flattened CircuitGraph in topological order.
class Interpreter {
public:
  /// Construct and validate an Interpreter for \p g.
  static llvm::Expected<Interpreter> create(CircuitGraph g) {
    Interpreter sim(std::move(g));
    for (const auto &p : sim.graph.inputs) {
      if (p.node >= sim.graph.nodes.size())
        return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                       "Unbound input port: %s",
                                       p.name.c_str());
      sim.inputMap[p.name] = p.node;
    }
    for (const auto &p : sim.graph.outputs) {
      if (p.node >= sim.graph.nodes.size())
        return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                       "Unbound output port: %s",
                                       p.name.c_str());
      sim.outputMap[p.name] = p.node;
    }
    sim.resetState();
    return sim;
  }

  /// Clear all node values and load constant and register initial values.
  void resetState() {
    std::fill(values.begin(), values.end(), 0ULL);
    for (const auto &n : graph.nodes) {
      if (n.kind == OpKind::Constant)
        values[n.id] = n.constVal & widthMask(n.width);
    }
    for (const auto &r : graph.regs) {
      values[r.qNode] = r.initVal & widthMask(graph.nodes[r.qNode].width);
    }
  }

  /// Drive a top-level input port, masked to its bit width.
  llvm::Error setInput(const std::string &port, uint64_t val) {
    auto it = inputMap.find(port);
    if (it == inputMap.end())
      return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                     "Unknown input port: %s", port.c_str());
    NodeId id = it->second;
    values[id] = val & widthMask(graph.nodes[id].width);
    return llvm::Error::success();
  }

  /// Read the current value of a top-level output port.
  llvm::Expected<uint64_t> getOutput(const std::string &port) const {
    auto it = outputMap.find(port);
    if (it == outputMap.end())
      return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                     "Unknown output port: %s", port.c_str());
    return values[it->second];
  }

  /// Evaluate combinational nodes once in topological order.
  llvm::Error evalComb() {
    for (NodeId id : graph.evalOrder) {
      const Node &n = graph.nodes[id];
      uint64_t mask = widthMask(n.width);

      switch (n.kind) {
      case OpKind::Input:
      case OpKind::Constant:
      case OpKind::Reg:
        break;
      case OpKind::Xor: {
        uint64_t acc = 0;
        for (NodeId src : n.inputs)
          acc ^= values[src];
        values[id] = acc & mask;
        break;
      }
      default:
        return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                       "OpKind not implemented yet on node: %s",
                                       n.name.c_str());
      }
    }
    return llvm::Error::success();
  }

  /// Print graph summary and topological evaluation order.
  void dumpGraph(llvm::raw_ostream &os) const {
    os << "=== CircuitGraph @" << graph.topName
       << " (nodes=" << graph.nodes.size() << ", regs=" << graph.regs.size()
       << ") ===\n";
    os << "Topo order:";
    for (NodeId id : graph.evalOrder) {
      os << " [" << id << ":" << graph.nodes[id].name << ":i"
         << graph.nodes[id].width << "]";
    }
    os << "\n";
  }

private:
  explicit Interpreter(CircuitGraph g)
      : graph(std::move(g)), values(graph.nodes.size(), 0ULL) {}

  CircuitGraph graph;
  std::vector<uint64_t> values;
  std::unordered_map<std::string, NodeId> inputMap;
  std::unordered_map<std::string, NodeId> outputMap;
};

} // namespace zsim

#endif // ZSIM_INTERPRETER_H
