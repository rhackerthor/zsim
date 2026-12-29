//===- CircuitGraph.h - Flattened circuit graph IR --------------*- C++ -*-===//
//
/// \file
/// Flattened circuit graph representation and topological sort.
//
//===----------------------------------------------------------------------===//

#ifndef ZSIM_CIRCUITGRAPH_H
#define ZSIM_CIRCUITGRAPH_H

#include "llvm/Support/Error.h"

#include <cstdint>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace zsim {

using NodeId = uint32_t;
using PortId = uint32_t;
constexpr NodeId kInvalidNode = std::numeric_limits<NodeId>::max();

/// Clock edge sensitivity for sequential registers.
enum class ClockEdge : uint8_t { Posedge, Negedge };

/// Node operation kinds grouped by hw, seq, and comb dialects.
enum class OpKind : uint8_t {
  // hw
  Input,
  Constant,

  // seq
  Reg,
  ToClock,
  FromClock,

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

  uint64_t constVal = 0;  ///< Constant payload for OpKind::Constant.
  uint32_t extractLo = 0; ///< Bit offset for OpKind::Extract.
  IcmpPred icmpPred = IcmpPred::None; ///< Predicate for OpKind::ICmp.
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
  ClockEdge clkEdge = ClockEdge::Posedge;
  bool rstAsync = false; ///< False for sync reset, true for async reset.
  uint64_t initVal = 0;  ///< Initial value from preset/seq.initial (default 0).
};

/// Flattened circuit graph with topological evaluation order.
struct CircuitGraph {
  std::string topName;

  std::vector<Node> nodes;
  std::vector<PortDesc> inputs;
  std::vector<PortDesc> outputs;
  std::vector<RegDesc> regs;

  std::unordered_map<std::string, NodeId> nameToId;
  /// Topological evaluation order produced by finalizeAndTopoSort().
  std::vector<NodeId> evalOrder;

  /// Append a node to the arena.
  ///
  /// \returns The assigned NodeId.
  NodeId addNode(OpKind kind, uint32_t width, std::string name = "");

  /// Build fanout lists, compute Kahn topological order, and detect comb loops.
  ///
  /// \returns An error if an invariant is violated or a combinational loop
  /// exists.
  llvm::Error finalizeAndTopoSort();
};

/// Build a bitmask for \p width bits, avoiding shift UB for 0 or >= 64.
///
/// \returns A bitmask with the lowest \p width bits set.
inline uint64_t widthMask(uint32_t width) {
  if (width == 0)
    return 0ULL;
  if (width >= 64)
    return ~0ULL;
  return (1ULL << width) - 1ULL;
}

/// Sign-extend the lowest \p width bits of \p val to 64 bits.
///
/// \returns The sign-extended 64-bit signed integer.
inline int64_t signExtend(uint64_t val, uint32_t width) {
  if (width == 0)
    return 0;
  if (width >= 64)
    return static_cast<int64_t>(val);
  uint64_t masked = val & widthMask(width);
  uint64_t signBit = 1ULL << (width - 1);
  if ((masked & signBit) != 0)
    masked |= ~widthMask(width);
  return static_cast<int64_t>(masked);
}

} // namespace zsim

#endif // ZSIM_CIRCUITGRAPH_H
