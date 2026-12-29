#include "zsim/Interpreter.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace zsim {

Interpreter::Interpreter(CircuitGraph g)
    : graph(std::move(g)), values(graph.nodes.size(), 0ULL),
      prevClks(graph.nodes.size(), 0), nextRegValues(graph.regs.size(), 0ULL) {}

llvm::Expected<Interpreter> Interpreter::create(CircuitGraph g) {
  Interpreter sim(std::move(g));
  const size_t numNodes = sim.graph.nodes.size();
  for (PortId i = 0; i < sim.graph.inputs.size(); ++i) {
    const auto &p = sim.graph.inputs[i];
    if (p.node >= numNodes)
      return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                     "Unbound input port: %s", p.name.c_str());
    sim.inputNameToPort[p.name] = i;
  }
  for (PortId i = 0; i < sim.graph.outputs.size(); ++i) {
    const auto &p = sim.graph.outputs[i];
    if (p.node >= numNodes)
      return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                     "Unbound output port: %s", p.name.c_str());
    sim.outputNameToPort[p.name] = i;
  }
  for (const auto &r : sim.graph.regs) {
    if (r.qNode >= numNodes || r.clkNode >= numNodes || r.nextNode >= numNodes)
      return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                     "Invalid register node binding");
    if (r.ceNode != kInvalidNode && r.ceNode >= numNodes)
      return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                     "Invalid register clock-enable node");
    if (r.rstNode != kInvalidNode &&
        (r.rstNode >= numNodes || r.rstValNode >= numNodes))
      return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                     "Invalid register reset node");
  }
  if (llvm::Error err = sim.resetState())
    return err;
  return sim;
}

llvm::Error Interpreter::resetState() {
  std::fill(values.begin(), values.end(), 0ULL);
  for (const auto &n : graph.nodes) {
    if (n.kind == OpKind::Constant)
      values[n.id] = n.constVal & widthMask(n.width);
  }
  for (const auto &r : graph.regs)
    values[r.qNode] = r.initVal & widthMask(graph.nodes[r.qNode].width);
  if (llvm::Error err = evalComb())
    return err;
  std::fill(prevClks.begin(), prevClks.end(), 0);
  for (const auto &r : graph.regs)
    prevClks[r.clkNode] = static_cast<uint8_t>(values[r.clkNode] & 1ULL);
  return llvm::Error::success();
}

llvm::Expected<PortId> Interpreter::findInput(llvm::StringRef name) const {
  auto it = inputNameToPort.find(name.str());
  if (it == inputNameToPort.end())
    return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                   "Unknown input port: %s",
                                   name.str().c_str());
  return it->second;
}

llvm::Expected<PortId> Interpreter::findOutput(llvm::StringRef name) const {
  auto it = outputNameToPort.find(name.str());
  if (it == outputNameToPort.end())
    return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                   "Unknown output port: %s",
                                   name.str().c_str());
  return it->second;
}

llvm::Error Interpreter::setInput(llvm::StringRef port, uint64_t val) {
  auto idOrErr = findInput(port);
  if (!idOrErr)
    return idOrErr.takeError();
  setInput(*idOrErr, val);
  return llvm::Error::success();
}

llvm::Expected<uint64_t> Interpreter::getOutput(llvm::StringRef port) const {
  auto idOrErr = findOutput(port);
  if (!idOrErr)
    return idOrErr.takeError();
  return getOutput(*idOrErr);
}

llvm::Error Interpreter::evalComb() {
  for (NodeId id : graph.evalOrder) {
    const Node &n = graph.nodes[id];
    uint64_t mask = widthMask(n.width);

    switch (n.kind) {
    case OpKind::Input:
    case OpKind::Constant:
    case OpKind::Reg:
      break;
    case OpKind::ToClock:
    case OpKind::FromClock:
      values[id] = values[n.inputs[0]] & 1ULL;
      break;
    case OpKind::Add: {
      uint64_t acc = 0;
      for (NodeId src : n.inputs)
        acc += values[src];
      values[id] = acc & mask;
      break;
    }
    case OpKind::Sub:
      values[id] = (values[n.inputs[0]] - values[n.inputs[1]]) & mask;
      break;
    case OpKind::Mul: {
      uint64_t acc = 1;
      for (NodeId src : n.inputs)
        acc *= values[src];
      values[id] = acc & mask;
      break;
    }
    case OpKind::DivU: {
      uint64_t rhs = values[n.inputs[1]] & mask;
      values[id] = rhs == 0 ? 0ULL : ((values[n.inputs[0]] & mask) / rhs);
      break;
    }
    case OpKind::DivS: {
      int64_t lhs = signExtend(values[n.inputs[0]], n.width);
      int64_t rhs = signExtend(values[n.inputs[1]], n.width);
      if (rhs == 0) {
        values[id] = 0ULL;
      } else if (lhs == std::numeric_limits<int64_t>::min() && rhs == -1) {
        values[id] = static_cast<uint64_t>(lhs) & mask;
      } else {
        values[id] = static_cast<uint64_t>(lhs / rhs) & mask;
      }
      break;
    }
    case OpKind::ModU: {
      uint64_t rhs = values[n.inputs[1]] & mask;
      values[id] = rhs == 0 ? 0ULL : ((values[n.inputs[0]] & mask) % rhs);
      break;
    }
    case OpKind::ModS: {
      int64_t lhs = signExtend(values[n.inputs[0]], n.width);
      int64_t rhs = signExtend(values[n.inputs[1]], n.width);
      if (rhs == 0 ||
          (lhs == std::numeric_limits<int64_t>::min() && rhs == -1)) {
        values[id] = 0ULL;
      } else {
        values[id] = static_cast<uint64_t>(lhs % rhs) & mask;
      }
      break;
    }
    case OpKind::And: {
      uint64_t acc = mask;
      for (NodeId src : n.inputs)
        acc &= values[src];
      values[id] = acc & mask;
      break;
    }
    case OpKind::Or: {
      uint64_t acc = 0;
      for (NodeId src : n.inputs)
        acc |= values[src];
      values[id] = acc & mask;
      break;
    }
    case OpKind::Xor: {
      uint64_t acc = 0;
      for (NodeId src : n.inputs)
        acc ^= values[src];
      values[id] = acc & mask;
      break;
    }
    case OpKind::Shl: {
      uint64_t lhs = values[n.inputs[0]] & mask;
      uint64_t shamt = values[n.inputs[1]];
      values[id] =
          (shamt >= n.width || n.width == 0) ? 0ULL : ((lhs << shamt) & mask);
      break;
    }
    case OpKind::ShrU: {
      uint64_t lhs = values[n.inputs[0]] & mask;
      uint64_t shamt = values[n.inputs[1]];
      values[id] = (shamt >= n.width || n.width == 0) ? 0ULL : (lhs >> shamt);
      break;
    }
    case OpKind::ShrS: {
      int64_t lhs = signExtend(values[n.inputs[0]], n.width);
      uint64_t shamt = values[n.inputs[1]];
      if (n.width == 0) {
        values[id] = 0ULL;
      } else if (shamt >= n.width) {
        values[id] = lhs < 0 ? mask : 0ULL;
      } else {
        values[id] = static_cast<uint64_t>(lhs >> shamt) & mask;
      }
      break;
    }
    case OpKind::ICmp: {
      uint32_t opWidth = graph.nodes[n.inputs[0]].width;
      uint64_t ul = values[n.inputs[0]] & widthMask(opWidth);
      uint64_t ur = values[n.inputs[1]] & widthMask(opWidth);
      int64_t sl = signExtend(ul, opWidth);
      int64_t sr = signExtend(ur, opWidth);
      bool res = false;
      switch (n.icmpPred) {
      case IcmpPred::Eq:
        res = (ul == ur);
        break;
      case IcmpPred::Ne:
        res = (ul != ur);
        break;
      case IcmpPred::Ult:
        res = (ul < ur);
        break;
      case IcmpPred::Ule:
        res = (ul <= ur);
        break;
      case IcmpPred::Ugt:
        res = (ul > ur);
        break;
      case IcmpPred::Uge:
        res = (ul >= ur);
        break;
      case IcmpPred::Slt:
        res = (sl < sr);
        break;
      case IcmpPred::Sle:
        res = (sl <= sr);
        break;
      case IcmpPred::Sgt:
        res = (sl > sr);
        break;
      case IcmpPred::Sge:
        res = (sl >= sr);
        break;
      case IcmpPred::None:
        return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                       "Missing ICmp predicate on node: %s",
                                       n.name.c_str());
      }
      values[id] = res ? 1ULL : 0ULL;
      break;
    }
    case OpKind::Mux:
      values[id] = ((values[n.inputs[0]] & 1ULL) != 0 ? values[n.inputs[1]]
                                                      : values[n.inputs[2]]) &
                   mask;
      break;
    case OpKind::Concat: {
      uint64_t acc = 0;
      for (NodeId src : n.inputs) {
        uint32_t sw = graph.nodes[src].width;
        if (sw == 0)
          continue;
        acc = (sw >= 64 ? 0ULL : (acc << sw)) | (values[src] & widthMask(sw));
      }
      values[id] = acc & mask;
      break;
    }
    case OpKind::Extract:
      values[id] = n.extractLo >= 64
                       ? 0ULL
                       : ((values[n.inputs[0]] >> n.extractLo) & mask);
      break;
    case OpKind::Replicate: {
      uint32_t sw = graph.nodes[n.inputs[0]].width;
      if (sw == 0 || n.width == 0) {
        values[id] = 0ULL;
        break;
      }
      uint64_t chunk = values[n.inputs[0]] & widthMask(sw);
      uint32_t count = n.width / sw;
      uint64_t acc = 0;
      for (uint32_t i = 0; i < count; ++i)
        acc = (sw >= 64 ? 0ULL : (acc << sw)) | chunk;
      values[id] = acc & mask;
      break;
    }
    }
  }
  return llvm::Error::success();
}

llvm::Error Interpreter::eval() {
  constexpr unsigned kMaxEvalIters = 64;
  for (unsigned iter = 0; iter < kMaxEvalIters; ++iter) {
    if (llvm::Error err = evalComb())
      return err;
    if (graph.regs.empty())
      return llvm::Error::success();

    for (size_t i = 0; i < graph.regs.size(); ++i) {
      const RegDesc &r = graph.regs[i];
      uint64_t regMask = widthMask(graph.nodes[r.qNode].width);
      uint8_t currClk = static_cast<uint8_t>(values[r.clkNode] & 1ULL);
      uint8_t prevClk = prevClks[r.clkNode];
      bool edge = r.clkEdge == ClockEdge::Posedge
                      ? (prevClk == 0 && currClk == 1)
                      : (prevClk == 1 && currClk == 0);
      bool rstActive =
          r.rstNode != kInvalidNode && (values[r.rstNode] & 1ULL) != 0ULL;
      bool ceActive =
          r.ceNode == kInvalidNode || (values[r.ceNode] & 1ULL) != 0ULL;

      uint64_t nextVal = values[r.qNode];
      if (r.rstAsync && rstActive) {
        nextVal = values[r.rstValNode] & regMask;
      } else if (edge) {
        if (!r.rstAsync && rstActive)
          nextVal = values[r.rstValNode] & regMask;
        else if (ceActive)
          nextVal = values[r.nextNode] & regMask;
      }
      nextRegValues[i] = nextVal;
    }

    for (const RegDesc &r : graph.regs)
      prevClks[r.clkNode] = static_cast<uint8_t>(values[r.clkNode] & 1ULL);

    bool anyChanged = false;
    for (size_t i = 0; i < graph.regs.size(); ++i) {
      NodeId q = graph.regs[i].qNode;
      if (values[q] != nextRegValues[i]) {
        values[q] = nextRegValues[i];
        anyChanged = true;
      }
    }
    if (!anyChanged)
      return llvm::Error::success();
  }
  return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                 "Sequential evaluation did not converge");
}

llvm::Error Interpreter::stepCycle(llvm::StringRef clkPort) {
  auto idOrErr = findInput(clkPort);
  if (!idOrErr)
    return idOrErr.takeError();
  setInput(*idOrErr, 0);
  if (llvm::Error err = eval())
    return err;
  setInput(*idOrErr, 1);
  return eval();
}

void Interpreter::dumpGraph(llvm::raw_ostream &os) const {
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

} // namespace zsim
