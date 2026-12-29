//===- CircuitGraph.h - Flattened circuit graph IR --------------*- C++ -*-===//
//
// Flattened circuit graph representation and topological sort.
//
//===----------------------------------------------------------------------===//

#ifndef ZSIM_CIRCUITGRAPH_H
#define ZSIM_CIRCUITGRAPH_H

#include "llvm/Support/Error.h"

#include <cstdint>
#include <limits>
#include <queue>
#include <string>
#include <unordered_map>
#include <vector>

namespace zsim {

using NodeId = uint32_t;
constexpr NodeId kInvalidNode = std::numeric_limits<NodeId>::max();

/// Node operation kinds grouped by hw, seq, and comb dialects.
enum class OpKind : uint8_t {
  // hw
  Input,
  Constant,

  // seq
  Reg,
  ToClock,

  // comb
  Add,
  Sub,
  Mul,
  DivU,
  DivS,
  ModU,
  ModS,
  And,
  Or,
  Xor,
  Shl,
  ShrU,
  ShrS,
  ICmp,
  Mux,       // [cond, trueVal, falseVal]
  Concat,    // [msb, ..., lsb]
  Extract,   // [src], offset in extractLo
  Replicate, // [src]
};

/// Integer comparison predicates for OpKind::ICmp.
enum class IcmpPred : uint8_t {
  None = 0,
  Eq,
  Ne,
  Ult,
  Ule,
  Ugt,
  Uge,
  Slt,
  Sle,
  Sgt,
  Sge
};

/// Single flattened SSA node in a CircuitGraph.
struct Node {
  NodeId id = kInvalidNode;
  OpKind kind = OpKind::Constant;
  uint32_t width = 0;
  std::string name;
  std::string loc;

  std::vector<NodeId> inputs;
  std::vector<NodeId> users;

  uint64_t constVal = 0;
  uint32_t extractLo = 0;
  IcmpPred icmpPred = IcmpPred::None;
};

/// Top-level module port descriptor.
struct PortDesc {
  std::string name;
  NodeId node = kInvalidNode;
  uint32_t width = 0;
};

/// Sequential register write-side semantics.
struct RegDesc {
  NodeId qNode = kInvalidNode;
  NodeId clkNode = kInvalidNode;
  NodeId nextNode = kInvalidNode;
  NodeId ceNode = kInvalidNode;
  NodeId rstNode = kInvalidNode;
  NodeId rstValNode = kInvalidNode;
  bool rstAsync = false;
  uint64_t initVal = 0;
};

/// Flattened circuit graph with topological evaluation order.
struct CircuitGraph {
  std::string topName;

  std::vector<Node> nodes;
  std::vector<PortDesc> inputs;
  std::vector<PortDesc> outputs;
  std::vector<RegDesc> regs;

  std::unordered_map<std::string, NodeId> nameToId;
  std::vector<NodeId> evalOrder;

  /// Append a node to the arena and return its NodeId.
  NodeId addNode(OpKind kind, uint32_t width, std::string name = "") {
    NodeId id = static_cast<NodeId>(nodes.size());
    Node n;
    n.id = id;
    n.kind = kind;
    n.width = width;
    n.name = std::move(name);
    if (!n.name.empty())
      nameToId[n.name] = id;
    nodes.push_back(std::move(n));
    return id;
  }

  /// Build fanout lists, compute Kahn topological order, and detect comb loops.
  llvm::Error finalizeAndTopoSort() {
    const size_t n = nodes.size();
    std::vector<uint32_t> inDegree(n, 0);

    for (auto &node : nodes)
      node.users.clear();

    for (const auto &node : nodes) {
      if (node.kind == OpKind::Reg && !node.inputs.empty())
        return llvm::createStringError(
            llvm::inconvertibleErrorCode(),
            "Invariant violated: Reg node must not have comb inputs");
      for (NodeId src : node.inputs) {
        if (src >= n)
          return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                         "Invalid input NodeId on node %s",
                                         node.name.c_str());
        nodes[src].users.push_back(node.id);
        ++inDegree[node.id];
      }
    }

    std::queue<NodeId> q;
    for (NodeId i = 0; i < n; ++i) {
      if (inDegree[i] == 0)
        q.push(i);
    }

    evalOrder.clear();
    evalOrder.reserve(n);
    while (!q.empty()) {
      NodeId u = q.front();
      q.pop();
      evalOrder.push_back(u);
      for (NodeId v : nodes[u].users) {
        if (--inDegree[v] == 0)
          q.push(v);
      }
    }

    if (evalOrder.size() != n) {
      std::string cycleNodes;
      for (NodeId i = 0; i < n; ++i) {
        if (inDegree[i] > 0)
          cycleNodes += " " + nodes[i].name;
      }
      return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                     "Combinational loop detected involving:%s",
                                     cycleNodes.c_str());
    }
    return llvm::Error::success();
  }
};

/// Return a bitmask for \p width bits, avoiding shift UB for 0 or >= 64.
inline uint64_t widthMask(uint32_t width) {
  if (width == 0)
    return 0ULL;
  if (width >= 64)
    return ~0ULL;
  return (1ULL << width) - 1ULL;
}

} // namespace zsim

#endif // ZSIM_CIRCUITGRAPH_H
