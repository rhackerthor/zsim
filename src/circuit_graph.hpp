/*
  flattened circuit graph and topological sort
*/

#pragma once

#include <cstdint>
#include <limits>
#include <queue>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace zsim {

using NodeId = uint32_t;
constexpr NodeId kInvalidNode = std::numeric_limits<NodeId>::max();

enum class OpKind : uint8_t {
    // hw
    Input,
    Constant,

    // seq
    Reg,
    ToClock,

    // comb
    Add, Sub, Mul,
    DivU, DivS, ModU, ModS,
    And, Or, Xor,
    Shl, ShrU, ShrS,
    ICmp,
    Mux,       // [cond, true_val, false_val]
    Concat,    // [msb, ..., lsb]
    Extract,   // [src], offset in extract_lo
    Replicate, // [src]
};

enum class IcmpPred : uint8_t {
    None = 0,
    Eq, Ne,
    Ult, Ule, Ugt, Uge,
    Slt, Sle, Sgt, Sge
};

struct Node {
    NodeId id = kInvalidNode;
    OpKind kind = OpKind::Constant;
    uint32_t width = 0;
    std::string name;
    std::string loc;

    std::vector<NodeId> inputs;
    std::vector<NodeId> users;

    uint64_t const_val = 0;
    uint32_t extract_lo = 0;
    IcmpPred icmp_pred = IcmpPred::None;
};

struct PortDesc {
    std::string name;
    NodeId node = kInvalidNode;
    uint32_t width = 0;
};

struct RegDesc {
    NodeId q_node = kInvalidNode;
    NodeId clk_node = kInvalidNode;
    NodeId next_node = kInvalidNode;
    NodeId ce_node = kInvalidNode;
    NodeId rst_node = kInvalidNode;
    NodeId rst_val_node = kInvalidNode;
    bool rst_async = false;
    uint64_t init_val = 0;
};

struct CircuitGraph {
    std::string top_name;

    std::vector<Node> nodes;
    std::vector<PortDesc> inputs;
    std::vector<PortDesc> outputs;
    std::vector<RegDesc> regs;

    std::unordered_map<std::string, NodeId> name_to_id;
    std::vector<NodeId> eval_order;

    NodeId add_node(OpKind kind, uint32_t width, std::string name = "") {
        NodeId id = static_cast<NodeId>(nodes.size());
        Node n;
        n.id = id;
        n.kind = kind;
        n.width = width;
        n.name = std::move(name);
        if (!n.name.empty()) {
            name_to_id[n.name] = id;
        }
        nodes.push_back(std::move(n));
        return id;
    }

    void finalize_and_topo_sort() {
        const size_t n = nodes.size();
        std::vector<uint32_t> in_degree(n, 0);

        for (auto& node : nodes) node.users.clear();

        for (const auto& node : nodes) {
            if (node.kind == OpKind::Reg && !node.inputs.empty()) {
                throw std::runtime_error("Invariant violated: Reg node must not have comb inputs");
            }
            for (NodeId src : node.inputs) {
                if (src >= n) {
                    throw std::runtime_error("Invalid input NodeId on node " + node.name);
                }
                nodes[src].users.push_back(node.id);
                in_degree[node.id]++;
            }
        }

        std::queue<NodeId> q;
        for (NodeId i = 0; i < n; ++i) {
            if (in_degree[i] == 0) q.push(i);
        }

        eval_order.clear();
        eval_order.reserve(n);
        while (!q.empty()) {
            NodeId u = q.front();
            q.pop();
            eval_order.push_back(u);
            for (NodeId v : nodes[u].users) {
                if (--in_degree[v] == 0) q.push(v);
            }
        }

        if (eval_order.size() != n) {
            std::string cycle_nodes;
            for (NodeId i = 0; i < n; ++i) {
                if (in_degree[i] > 0) {
                    cycle_nodes += " " + nodes[i].name;
                }
            }
            throw std::runtime_error("Combinational loop detected involving:" + cycle_nodes);
        }
    }
};

inline uint64_t width_mask(uint32_t width) {
    if (width == 0) return 0ULL;
    if (width >= 64) return ~0ULL;
    return (1ULL << width) - 1ULL;
}

} // namespace zsim
