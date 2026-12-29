#include "zsim/MLIRParser.h"

#include "circt/Dialect/Comb/CombDialect.h"
#include "circt/Dialect/Comb/CombOps.h"
#include "circt/Dialect/HW/HWDialect.h"
#include "circt/Dialect/HW/HWOps.h"
#include "circt/Dialect/HW/HWTypes.h"
#include "circt/Dialect/Seq/SeqDialect.h"
#include "circt/Dialect/Seq/SeqOps.h"
#include "circt/Dialect/Seq/SeqTypes.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/MLIRContext.h"
#include "mlir/Parser/Parser.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/Support/Casting.h"

#include <cstdint>
#include <optional>
#include <string>

namespace zsim {

static llvm::Expected<uint32_t> getIntWidth(mlir::Type type,
                                            llvm::StringRef ctxName) {
  if (llvm::isa<circt::seq::ClockType>(type))
    return 1;
  uint32_t width = 0;
  if (auto intTy = llvm::dyn_cast<mlir::IntegerType>(type)) {
    width = intTy.getWidth();
  } else {
    int64_t bw = circt::hw::getBitWidth(type);
    if (bw < 0)
      return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                     "Unsupported type on %s",
                                     ctxName.str().c_str());
    width = static_cast<uint32_t>(bw);
  }
  if (width > 64)
    return llvm::createStringError(
        llvm::inconvertibleErrorCode(),
        "Bit width > 64 not supported yet on %s (got i%u)",
        ctxName.str().c_str(), width);
  return width;
}

static IcmpPred mapIcmpPred(circt::comb::ICmpPredicate pred) {
  switch (pred) {
  case circt::comb::ICmpPredicate::eq:
  case circt::comb::ICmpPredicate::ceq:
  case circt::comb::ICmpPredicate::weq:
    return IcmpPred::Eq;
  case circt::comb::ICmpPredicate::ne:
  case circt::comb::ICmpPredicate::cne:
  case circt::comb::ICmpPredicate::wne:
    return IcmpPred::Ne;
  case circt::comb::ICmpPredicate::ult:
    return IcmpPred::Ult;
  case circt::comb::ICmpPredicate::ule:
    return IcmpPred::Ule;
  case circt::comb::ICmpPredicate::ugt:
    return IcmpPred::Ugt;
  case circt::comb::ICmpPredicate::uge:
    return IcmpPred::Uge;
  case circt::comb::ICmpPredicate::slt:
    return IcmpPred::Slt;
  case circt::comb::ICmpPredicate::sle:
    return IcmpPred::Sle;
  case circt::comb::ICmpPredicate::sgt:
    return IcmpPred::Sgt;
  case circt::comb::ICmpPredicate::sge:
    return IcmpPred::Sge;
  }
  return IcmpPred::None;
}

static llvm::Expected<NodeId>
lookupValue(const llvm::DenseMap<mlir::Value, NodeId> &valToId, mlir::Value val,
            llvm::StringRef opName) {
  auto it = valToId.find(val);
  if (it == valToId.end())
    return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                   "Undefined MLIR operand in op: %s",
                                   opName.str().c_str());
  return it->second;
}

static std::optional<OpKind> classifySimpleOp(mlir::Operation &op) {
  if (llvm::isa<circt::comb::AddOp>(&op))
    return OpKind::Add;
  if (llvm::isa<circt::comb::SubOp>(&op))
    return OpKind::Sub;
  if (llvm::isa<circt::comb::MulOp>(&op))
    return OpKind::Mul;
  if (llvm::isa<circt::comb::DivUOp>(&op))
    return OpKind::DivU;
  if (llvm::isa<circt::comb::DivSOp>(&op))
    return OpKind::DivS;
  if (llvm::isa<circt::comb::ModUOp>(&op))
    return OpKind::ModU;
  if (llvm::isa<circt::comb::ModSOp>(&op))
    return OpKind::ModS;
  if (llvm::isa<circt::comb::AndOp>(&op))
    return OpKind::And;
  if (llvm::isa<circt::comb::OrOp>(&op))
    return OpKind::Or;
  if (llvm::isa<circt::comb::XorOp>(&op))
    return OpKind::Xor;
  if (llvm::isa<circt::comb::ShlOp>(&op))
    return OpKind::Shl;
  if (llvm::isa<circt::comb::ShrUOp>(&op))
    return OpKind::ShrU;
  if (llvm::isa<circt::comb::ShrSOp>(&op))
    return OpKind::ShrS;
  if (llvm::isa<circt::comb::MuxOp>(&op))
    return OpKind::Mux;
  if (llvm::isa<circt::comb::ConcatOp>(&op))
    return OpKind::Concat;
  if (llvm::isa<circt::comb::ReplicateOp>(&op))
    return OpKind::Replicate;
  if (llvm::isa<circt::seq::ToClockOp>(&op))
    return OpKind::ToClock;
  if (llvm::isa<circt::seq::FromClockOp>(&op))
    return OpKind::FromClock;
  return std::nullopt;
}

static llvm::Error
registerOp(mlir::Operation &op, CircuitGraph &g,
           llvm::DenseMap<mlir::Value, NodeId> &valToId,
           llvm::DenseMap<mlir::Operation *, size_t> &regOpToIdx) {
  if (llvm::isa<circt::hw::OutputOp>(&op))
    return llvm::Error::success();

  llvm::StringRef opName = op.getName().getStringRef();
  if (auto constOp = llvm::dyn_cast<circt::hw::ConstantOp>(&op)) {
    mlir::Value res = constOp.getResult();
    auto wOrErr = getIntWidth(res.getType(), opName);
    if (!wOrErr)
      return wOrErr.takeError();
    NodeId id = g.addNode(OpKind::Constant, *wOrErr,
                          "%c" + std::to_string(g.nodes.size()));
    g.nodes[id].constVal =
        constOp.getValue().getZExtValue() & widthMask(*wOrErr);
    valToId[res] = id;
    return llvm::Error::success();
  }

  if (auto firReg = llvm::dyn_cast<circt::seq::FirRegOp>(&op)) {
    mlir::Value res = firReg.getData();
    auto wOrErr = getIntWidth(res.getType(), opName);
    if (!wOrErr)
      return wOrErr.takeError();
    std::string regName = firReg.getName().empty()
                              ? "%r" + std::to_string(g.nodes.size())
                              : "%" + firReg.getName().str();
    NodeId id = g.addNode(OpKind::Reg, *wOrErr, std::move(regName));
    valToId[res] = id;
    RegDesc desc;
    desc.qNode = id;
    desc.rstAsync = firReg.getIsAsync();
    if (auto preset = firReg.getPreset())
      desc.initVal = preset->getZExtValue() & widthMask(*wOrErr);
    regOpToIdx[&op] = g.regs.size();
    g.regs.push_back(desc);
    return llvm::Error::success();
  }

  if (auto compReg = llvm::dyn_cast<circt::seq::CompRegOp>(&op)) {
    if (compReg.getInitialValue())
      return llvm::createStringError(
          llvm::inconvertibleErrorCode(),
          "seq.compreg initial value is not supported yet");
    mlir::Value res = compReg.getData();
    auto wOrErr = getIntWidth(res.getType(), opName);
    if (!wOrErr)
      return wOrErr.takeError();
    std::string regName =
        compReg.getName().has_value() && !compReg.getName()->empty()
            ? "%" + compReg.getName()->str()
            : "%r" + std::to_string(g.nodes.size());
    NodeId id = g.addNode(OpKind::Reg, *wOrErr, std::move(regName));
    valToId[res] = id;
    RegDesc desc;
    desc.qNode = id;
    regOpToIdx[&op] = g.regs.size();
    g.regs.push_back(desc);
    return llvm::Error::success();
  }

  if (auto ceReg = llvm::dyn_cast<circt::seq::CompRegClockEnabledOp>(&op)) {
    if (ceReg.getInitialValue())
      return llvm::createStringError(
          llvm::inconvertibleErrorCode(),
          "seq.compreg.ce initial value is not supported yet");
    mlir::Value res = ceReg.getData();
    auto wOrErr = getIntWidth(res.getType(), opName);
    if (!wOrErr)
      return wOrErr.takeError();
    std::string regName =
        ceReg.getName().has_value() && !ceReg.getName()->empty()
            ? "%" + ceReg.getName()->str()
            : "%r" + std::to_string(g.nodes.size());
    NodeId id = g.addNode(OpKind::Reg, *wOrErr, std::move(regName));
    valToId[res] = id;
    RegDesc desc;
    desc.qNode = id;
    regOpToIdx[&op] = g.regs.size();
    g.regs.push_back(desc);
    return llvm::Error::success();
  }

  if (auto icmpOp = llvm::dyn_cast<circt::comb::ICmpOp>(&op)) {
    mlir::Value res = icmpOp.getResult();
    auto wOrErr = getIntWidth(res.getType(), opName);
    if (!wOrErr)
      return wOrErr.takeError();
    NodeId id =
        g.addNode(OpKind::ICmp, *wOrErr, "%v" + std::to_string(g.nodes.size()));
    g.nodes[id].icmpPred = mapIcmpPred(icmpOp.getPredicate());
    valToId[res] = id;
    return llvm::Error::success();
  }

  if (auto extractOp = llvm::dyn_cast<circt::comb::ExtractOp>(&op)) {
    mlir::Value res = extractOp.getResult();
    auto wOrErr = getIntWidth(res.getType(), opName);
    if (!wOrErr)
      return wOrErr.takeError();
    NodeId id = g.addNode(OpKind::Extract, *wOrErr,
                          "%v" + std::to_string(g.nodes.size()));
    g.nodes[id].extractLo = extractOp.getLowBit();
    valToId[res] = id;
    return llvm::Error::success();
  }

  if (auto kind = classifySimpleOp(op)) {
    mlir::Value res = op.getResult(0);
    auto wOrErr = getIntWidth(res.getType(), opName);
    if (!wOrErr)
      return wOrErr.takeError();
    NodeId id =
        g.addNode(*kind, *wOrErr, "%v" + std::to_string(g.nodes.size()));
    valToId[res] = id;
    return llvm::Error::success();
  }

  return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                 "Unsupported MLIR op: %s",
                                 opName.str().c_str());
}

static llvm::Error
linkRegReset(RegDesc &desc, mlir::Value rst, mlir::Value rstVal,
             llvm::StringRef opName,
             const llvm::DenseMap<mlir::Value, NodeId> &valToId) {
  if (!rst)
    return llvm::Error::success();
  auto rstId = lookupValue(valToId, rst, opName);
  if (!rstId)
    return rstId.takeError();
  auto valId = lookupValue(valToId, rstVal, opName);
  if (!valId)
    return valId.takeError();
  desc.rstNode = *rstId;
  desc.rstValNode = *valId;
  return llvm::Error::success();
}

static llvm::Error
linkOp(mlir::Operation &op, CircuitGraph &g,
       const llvm::DenseMap<mlir::Value, NodeId> &valToId,
       const llvm::DenseMap<mlir::Operation *, size_t> &regOpToIdx) {
  llvm::StringRef opName = op.getName().getStringRef();
  if (llvm::isa<circt::hw::ConstantOp>(&op))
    return llvm::Error::success();

  if (auto outOp = llvm::dyn_cast<circt::hw::OutputOp>(&op)) {
    if (outOp.getNumOperands() != g.outputs.size())
      return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                     "hw.output count mismatch in %s",
                                     g.topName.c_str());
    for (size_t i = 0; i < outOp.getNumOperands(); ++i) {
      auto srcOrErr = lookupValue(valToId, outOp.getOperand(i), opName);
      if (!srcOrErr)
        return srcOrErr.takeError();
      g.outputs[i].node = *srcOrErr;
    }
    return llvm::Error::success();
  }

  if (auto firReg = llvm::dyn_cast<circt::seq::FirRegOp>(&op)) {
    RegDesc &desc = g.regs[regOpToIdx.at(&op)];
    auto nextId = lookupValue(valToId, firReg.getNext(), opName);
    if (!nextId)
      return nextId.takeError();
    auto clkId = lookupValue(valToId, firReg.getClk(), opName);
    if (!clkId)
      return clkId.takeError();
    desc.nextNode = *nextId;
    desc.clkNode = *clkId;
    return linkRegReset(desc, firReg.getReset(), firReg.getResetValue(), opName,
                        valToId);
  }

  if (auto compReg = llvm::dyn_cast<circt::seq::CompRegOp>(&op)) {
    RegDesc &desc = g.regs[regOpToIdx.at(&op)];
    auto nextId = lookupValue(valToId, compReg.getInput(), opName);
    if (!nextId)
      return nextId.takeError();
    auto clkId = lookupValue(valToId, compReg.getClk(), opName);
    if (!clkId)
      return clkId.takeError();
    desc.nextNode = *nextId;
    desc.clkNode = *clkId;
    return linkRegReset(desc, compReg.getReset(), compReg.getResetValue(),
                        opName, valToId);
  }

  if (auto ceReg = llvm::dyn_cast<circt::seq::CompRegClockEnabledOp>(&op)) {
    RegDesc &desc = g.regs[regOpToIdx.at(&op)];
    auto nextId = lookupValue(valToId, ceReg.getInput(), opName);
    if (!nextId)
      return nextId.takeError();
    auto clkId = lookupValue(valToId, ceReg.getClk(), opName);
    if (!clkId)
      return clkId.takeError();
    auto ceId = lookupValue(valToId, ceReg.getClockEnable(), opName);
    if (!ceId)
      return ceId.takeError();
    desc.nextNode = *nextId;
    desc.clkNode = *clkId;
    desc.ceNode = *ceId;
    return linkRegReset(desc, ceReg.getReset(), ceReg.getResetValue(), opName,
                        valToId);
  }

  auto idOrErr = lookupValue(valToId, op.getResult(0), opName);
  if (!idOrErr)
    return idOrErr.takeError();
  for (mlir::Value operand : op.getOperands()) {
    auto srcOrErr = lookupValue(valToId, operand, opName);
    if (!srcOrErr)
      return srcOrErr.takeError();
    g.nodes[*idOrErr].inputs.push_back(*srcOrErr);
  }
  return llvm::Error::success();
}

llvm::Expected<CircuitGraph> parseHwMlir(const std::string &path) {
  mlir::MLIRContext ctx;
  ctx.loadDialect<circt::hw::HWDialect, circt::comb::CombDialect,
                  circt::seq::SeqDialect>();

  auto mod = mlir::parseSourceFile<mlir::ModuleOp>(path, &ctx);
  if (!mod)
    return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                   "CIRCT failed to parse MLIR file: %s",
                                   path.c_str());

  auto hwMods = mod->getOps<circt::hw::HWModuleOp>();
  if (hwMods.empty())
    return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                   "No hw.module found in %s", path.c_str());
  circt::hw::HWModuleOp hwMod = *hwMods.begin();

  CircuitGraph g;
  g.topName = hwMod.getModuleName().str();
  auto modTy = hwMod.getModuleType();
  mlir::Block *body = hwMod.getBodyBlock();

  size_t numIn = modTy.getNumInputs();
  if (body->getNumArguments() != numIn)
    return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                   "hw.module argument count mismatch in %s",
                                   g.topName.c_str());

  llvm::DenseMap<mlir::Value, NodeId> valToId;
  for (size_t i = 0; i < numIn; ++i) {
    std::string name = modTy.getInputName(i).str();
    auto wOrErr = getIntWidth(modTy.getInputType(i), name);
    if (!wOrErr)
      return wOrErr.takeError();
    NodeId id = g.addNode(OpKind::Input, *wOrErr, "%" + name);
    valToId[body->getArgument(i)] = id;
    g.inputs.push_back({name, id, *wOrErr});
  }

  for (size_t i = 0; i < modTy.getNumOutputs(); ++i) {
    std::string name = modTy.getOutputName(i).str();
    auto wOrErr = getIntWidth(modTy.getOutputType(i), name);
    if (!wOrErr)
      return wOrErr.takeError();
    g.outputs.push_back({name, kInvalidNode, *wOrErr});
  }

  llvm::DenseMap<mlir::Operation *, size_t> regOpToIdx;

  // Pass 1: register op result nodes (hw.module is a graph region).
  for (mlir::Operation &op : body->getOperations()) {
    if (llvm::Error err = registerOp(op, g, valToId, regOpToIdx))
      return err;
  }

  // Pass 2: connect operands, register write-side ports, and module outputs.
  for (mlir::Operation &op : body->getOperations()) {
    if (llvm::Error err = linkOp(op, g, valToId, regOpToIdx))
      return err;
  }

  if (llvm::Error err = g.finalizeAndTopoSort())
    return err;
  return g;
}

} // namespace zsim
