//===- MLIRParser.h - CIRCT hw/comb/seq MLIR parser -------------*- C++ -*-===//
//
// Parses CIRCT hw/comb/seq MLIR into a flattened CircuitGraph.
//
//===----------------------------------------------------------------------===//

#ifndef ZSIM_MLIRPARSER_H
#define ZSIM_MLIRPARSER_H

#include "zsim/CircuitGraph.h"

#include "circt/Dialect/Comb/CombDialect.h"
#include "circt/Dialect/Comb/CombOps.h"
#include "circt/Dialect/HW/HWDialect.h"
#include "circt/Dialect/HW/HWOps.h"
#include "circt/Dialect/HW/HWTypes.h"
#include "circt/Dialect/Seq/SeqDialect.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/MLIRContext.h"
#include "mlir/Parser/Parser.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/Support/Casting.h"
#include "llvm/Support/Error.h"

#include <cstdint>
#include <string>

namespace zsim {

namespace detail {

inline llvm::Expected<uint32_t> getIntWidth(mlir::Type type,
                                            llvm::StringRef ctxName) {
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

inline llvm::Expected<NodeId>
lookupValue(const llvm::DenseMap<mlir::Value, NodeId> &valToId, mlir::Value val,
            llvm::StringRef opName) {
  auto it = valToId.find(val);
  if (it == valToId.end())
    return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                   "Undefined MLIR operand in op: %s",
                                   opName.str().c_str());
  return it->second;
}

} // namespace detail

/// Parse the first hw.module in \p path into a topologically sorted
/// CircuitGraph.
inline llvm::Expected<CircuitGraph> parseHwMlir(const std::string &path) {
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
    auto wOrErr = detail::getIntWidth(modTy.getInputType(i), name);
    if (!wOrErr)
      return wOrErr.takeError();
    NodeId id = g.addNode(OpKind::Input, *wOrErr, "%" + name);
    valToId[body->getArgument(i)] = id;
    g.inputs.push_back({name, id, *wOrErr});
  }

  for (size_t i = 0; i < modTy.getNumOutputs(); ++i) {
    std::string name = modTy.getOutputName(i).str();
    auto wOrErr = detail::getIntWidth(modTy.getOutputType(i), name);
    if (!wOrErr)
      return wOrErr.takeError();
    g.outputs.push_back({name, kInvalidNode, *wOrErr});
  }

  // Pass 1: register op result nodes (hw.module is a graph region).
  for (mlir::Operation &op : body->getOperations()) {
    if (auto xorOp = llvm::dyn_cast<circt::comb::XorOp>(&op)) {
      mlir::Value res = xorOp.getResult();
      auto wOrErr =
          detail::getIntWidth(res.getType(), op.getName().getStringRef());
      if (!wOrErr)
        return wOrErr.takeError();
      NodeId id = g.addNode(OpKind::Xor, *wOrErr,
                            "%v" + std::to_string(g.nodes.size()));
      valToId[res] = id;
    } else if (llvm::isa<circt::hw::OutputOp>(&op)) {
    } else {
      return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                     "Unsupported MLIR op: %s",
                                     op.getName().getStringRef().str().c_str());
    }
  }

  // Pass 2: connect operands and outputs.
  for (mlir::Operation &op : body->getOperations()) {
    if (auto xorOp = llvm::dyn_cast<circt::comb::XorOp>(&op)) {
      auto idOrErr = detail::lookupValue(valToId, xorOp.getResult(),
                                         op.getName().getStringRef());
      if (!idOrErr)
        return idOrErr.takeError();
      for (mlir::Value operand : xorOp.getInputs()) {
        auto srcOrErr =
            detail::lookupValue(valToId, operand, op.getName().getStringRef());
        if (!srcOrErr)
          return srcOrErr.takeError();
        g.nodes[*idOrErr].inputs.push_back(*srcOrErr);
      }
    } else if (auto outOp = llvm::dyn_cast<circt::hw::OutputOp>(&op)) {
      if (outOp.getNumOperands() != g.outputs.size())
        return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                       "hw.output count mismatch in %s",
                                       g.topName.c_str());
      for (size_t i = 0; i < outOp.getNumOperands(); ++i) {
        auto srcOrErr = detail::lookupValue(valToId, outOp.getOperand(i),
                                            op.getName().getStringRef());
        if (!srcOrErr)
          return srcOrErr.takeError();
        g.outputs[i].node = *srcOrErr;
      }
    }
  }

  if (llvm::Error err = g.finalizeAndTopoSort())
    return err;
  return g;
}

} // namespace zsim

#endif // ZSIM_MLIRPARSER_H
