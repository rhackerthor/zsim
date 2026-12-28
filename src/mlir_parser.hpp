/*
  CIRCT hw/comb/seq MLIR parser
*/

#pragma once

#include "circuit_graph.hpp"

#include "circt/Dialect/Comb/CombDialect.h"
#include "circt/Dialect/Comb/CombOps.h"
#include "circt/Dialect/HW/HWDialect.h"
#include "circt/Dialect/HW/HWOps.h"
#include "circt/Dialect/HW/HWTypes.h"
#include "circt/Dialect/Seq/SeqDialect.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/Support/Casting.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/MLIRContext.h"
#include "mlir/Parser/Parser.h"

#include <cstdint>
#include <stdexcept>
#include <string>

namespace zsim {

namespace detail {

inline uint32_t get_int_width(mlir::Type type, llvm::StringRef ctx_name) {
    uint32_t width = 0;
    if (auto int_ty = llvm::dyn_cast<mlir::IntegerType>(type)) {
        width = int_ty.getWidth();
    } else {
        int64_t bw = circt::hw::getBitWidth(type);
        if (bw < 0) {
            throw std::runtime_error("Unsupported type on " + ctx_name.str());
        }
        width = static_cast<uint32_t>(bw);
    }
    if (width > 64) {
        throw std::runtime_error("Bit width > 64 not supported yet on " +
                                 ctx_name.str() + " (got i" +
                                 std::to_string(width) + ")");
    }
    return width;
}

inline NodeId lookup_value(const llvm::DenseMap<mlir::Value, NodeId>& val_to_id,
                           mlir::Value val,
                           llvm::StringRef op_name) {
    auto it = val_to_id.find(val);
    if (it == val_to_id.end()) {
        throw std::runtime_error("Undefined MLIR operand in op: " + op_name.str());
    }
    return it->second;
}

} // namespace detail

inline CircuitGraph parse_hw_mlir(const std::string& path) {
    mlir::MLIRContext ctx;
    ctx.loadDialect<circt::hw::HWDialect,
                    circt::comb::CombDialect,
                    circt::seq::SeqDialect>();

    auto mod = mlir::parseSourceFile<mlir::ModuleOp>(path, &ctx);
    if (!mod) {
        throw std::runtime_error("CIRCT failed to parse MLIR file: " + path);
    }

    auto hw_mods = mod->getOps<circt::hw::HWModuleOp>();
    if (hw_mods.empty()) {
        throw std::runtime_error("No hw.module found in " + path);
    }
    circt::hw::HWModuleOp hw_mod = *hw_mods.begin();

    CircuitGraph g;
    g.top_name = hw_mod.getModuleName().str();
    auto mod_ty = hw_mod.getModuleType();
    mlir::Block* body = hw_mod.getBodyBlock();

    size_t num_in = mod_ty.getNumInputs();
    if (body->getNumArguments() != num_in) {
        throw std::runtime_error("hw.module argument count mismatch in " + g.top_name);
    }

    llvm::DenseMap<mlir::Value, NodeId> val_to_id;
    for (size_t i = 0; i < num_in; ++i) {
        std::string name = mod_ty.getInputName(i).str();
        uint32_t w = detail::get_int_width(mod_ty.getInputType(i), name);
        NodeId id = g.add_node(OpKind::Input, w, "%" + name);
        val_to_id[body->getArgument(i)] = id;
        g.inputs.push_back({name, id, w});
    }

    for (size_t i = 0; i < mod_ty.getNumOutputs(); ++i) {
        std::string name = mod_ty.getOutputName(i).str();
        uint32_t w = detail::get_int_width(mod_ty.getOutputType(i), name);
        g.outputs.push_back({name, kInvalidNode, w});
    }

    /* pass 1: register op result nodes (hw.module is a graph region) */
    for (mlir::Operation& op : body->getOperations()) {
        if (auto xor_op = llvm::dyn_cast<circt::comb::XorOp>(&op)) {
            mlir::Value res = xor_op.getResult();
            uint32_t w = detail::get_int_width(res.getType(), op.getName().getStringRef());
            NodeId id = g.add_node(OpKind::Xor, w, "%v" + std::to_string(g.nodes.size()));
            val_to_id[res] = id;
        } else if (llvm::isa<circt::hw::OutputOp>(&op)) {
        } else {
            throw std::runtime_error("Unsupported MLIR op: " +
                                     op.getName().getStringRef().str());
        }
    }

    /* pass 2: connect operands and outputs */
    for (mlir::Operation& op : body->getOperations()) {
        if (auto xor_op = llvm::dyn_cast<circt::comb::XorOp>(&op)) {
            NodeId id = detail::lookup_value(
                val_to_id, xor_op.getResult(), op.getName().getStringRef());
            for (mlir::Value operand : xor_op.getInputs()) {
                g.nodes[id].inputs.push_back(
                    detail::lookup_value(val_to_id, operand, op.getName().getStringRef()));
            }
        } else if (auto out_op = llvm::dyn_cast<circt::hw::OutputOp>(&op)) {
            if (out_op.getNumOperands() != g.outputs.size()) {
                throw std::runtime_error("hw.output count mismatch in " + g.top_name);
            }
            for (size_t i = 0; i < out_op.getNumOperands(); ++i) {
                g.outputs[i].node = detail::lookup_value(
                    val_to_id, out_op.getOperand(i), op.getName().getStringRef());
            }
        }
    }

    g.finalize_and_topo_sort();
    return g;
}

} // namespace zsim
