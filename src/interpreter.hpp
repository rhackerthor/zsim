/*
  levelized circuit graph interpreter
*/

#pragma once

#include "circuit_graph.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace zsim {

class Interpreter {
public:
    explicit Interpreter(CircuitGraph g)
        : graph_(std::move(g)), values_(graph_.nodes.size(), 0ULL) {
        for (const auto& p : graph_.inputs) {
            if (p.node >= graph_.nodes.size()) {
                throw std::runtime_error("Unbound input port: " + p.name);
            }
            input_map_[p.name] = p.node;
        }
        for (const auto& p : graph_.outputs) {
            if (p.node >= graph_.nodes.size()) {
                throw std::runtime_error("Unbound output port: " + p.name);
            }
            output_map_[p.name] = p.node;
        }
        reset_state();
    }

    void reset_state() {
        std::fill(values_.begin(), values_.end(), 0ULL);
        for (const auto& n : graph_.nodes) {
            if (n.kind == OpKind::Constant) {
                values_[n.id] = n.const_val & width_mask(n.width);
            }
        }
        for (const auto& r : graph_.regs) {
            values_[r.q_node] = r.init_val & width_mask(graph_.nodes[r.q_node].width);
        }
    }

    void set_input(const std::string& port, uint64_t val) {
        NodeId id = input_map_.at(port);
        values_[id] = val & width_mask(graph_.nodes[id].width);
    }

    uint64_t get_output(const std::string& port) const {
        return values_[output_map_.at(port)];
    }

    void eval_comb() {
        for (NodeId id : graph_.eval_order) {
            const Node& n = graph_.nodes[id];
            uint64_t mask = width_mask(n.width);

            switch (n.kind) {
                case OpKind::Input:
                case OpKind::Constant:
                case OpKind::Reg:
                    break;
                case OpKind::Xor: {
                    uint64_t acc = 0;
                    for (NodeId src : n.inputs) acc ^= values_[src];
                    values_[id] = acc & mask;
                    break;
                }
                default:
                    throw std::runtime_error("OpKind not implemented yet on node: " + n.name);
            }
        }
    }

    void dump_graph(std::ostream& os) const {
        os << "=== CircuitGraph @" << graph_.top_name
           << " (nodes=" << graph_.nodes.size()
           << ", regs=" << graph_.regs.size() << ") ===\n";
        os << "Topo order:";
        for (NodeId id : graph_.eval_order) {
            os << " [" << id << ":" << graph_.nodes[id].name
               << ":i" << graph_.nodes[id].width << "]";
        }
        os << "\n";
    }

private:
    CircuitGraph graph_;
    std::vector<uint64_t> values_;
    std::unordered_map<std::string, NodeId> input_map_;
    std::unordered_map<std::string, NodeId> output_map_;
};

} // namespace zsim
