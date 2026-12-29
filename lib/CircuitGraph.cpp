#include "zsim/CircuitGraph.h"

#include <queue>
#include <utility>

namespace zsim {

NodeId CircuitGraph::addNode(OpKind kind, uint32_t width, std::string name) {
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

llvm::Error CircuitGraph::finalizeAndTopoSort() {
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

} // namespace zsim
