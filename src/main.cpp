#include "zsim/Interpreter.h"
#include "zsim/MLIRParser.h"

#include "llvm/ADT/StringRef.h"
#include "llvm/Support/Error.h"
#include "llvm/Support/raw_ostream.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

static int failFast(llvm::Error err) {
  llvm::errs() << "[FAIL-FAST] " << llvm::toString(std::move(err)) << "\n";
  return 1;
}

static void printOutputs(const zsim::Interpreter &sim, llvm::raw_ostream &os) {
  const auto &outputs = sim.getGraph().outputs;
  for (zsim::PortId i = 0; i < outputs.size(); ++i) {
    if (i > 0)
      os << ", ";
    os << outputs[i].name << "=" << sim.getOutput(i);
  }
  os << "\n";
}

int main(int argc, char **argv) {
  std::string mlirPath;
  bool dump = false;
  std::string clkPort;
  uint64_t cycles = 0;
  std::vector<std::pair<std::string, uint64_t>> initInputs;

  for (int i = 1; i < argc; ++i) {
    llvm::StringRef arg(argv[i]);
    if (arg == "--dump") {
      dump = true;
    } else if (arg == "--clk" && i + 1 < argc) {
      clkPort = argv[++i];
    } else if (arg == "--cycles" && i + 1 < argc) {
      llvm::StringRef valStr(argv[++i]);
      if (valStr.getAsInteger(0, cycles)) {
        llvm::errs() << "Invalid --cycles value: " << valStr << "\n";
        return 1;
      }
    } else if (arg == "--set" && i + 1 < argc) {
      llvm::StringRef spec(argv[++i]);
      auto [port, valStr] = spec.split('=');
      uint64_t val = 0;
      if (port.empty() || valStr.empty() || valStr.getAsInteger(0, val)) {
        llvm::errs() << "Invalid --set argument (expected port=val): " << spec
                     << "\n";
        return 1;
      }
      initInputs.emplace_back(port.str(), val);
    } else if (!arg.starts_with("-") && mlirPath.empty()) {
      mlirPath = arg.str();
    } else {
      llvm::errs() << "Usage: " << argv[0]
                   << " <design.mlir> [--dump] [--set port=val]"
                   << " [--clk port --cycles N]\n";
      return 1;
    }
  }

  if (mlirPath.empty()) {
    llvm::errs() << "Usage: " << argv[0]
                 << " <design.mlir> [--dump] [--set port=val]"
                 << " [--clk port --cycles N]\n";
    return 1;
  }

  auto graphOrErr = zsim::parseHwMlir(mlirPath);
  if (!graphOrErr)
    return failFast(graphOrErr.takeError());

  auto simOrErr = zsim::Interpreter::create(std::move(*graphOrErr));
  if (!simOrErr)
    return failFast(simOrErr.takeError());

  zsim::Interpreter &sim = *simOrErr;
  if (dump)
    sim.dumpGraph(llvm::outs());

  for (const auto &[port, val] : initInputs) {
    if (llvm::Error err = sim.setInput(port, val))
      return failFast(std::move(err));
  }

  if (cycles == 0) {
    if (llvm::Error err = sim.eval())
      return failFast(std::move(err));
    printOutputs(sim, llvm::outs());
    return 0;
  }

  if (clkPort.empty()) {
    llvm::errs() << "--cycles requires --clk <port>\n";
    return 1;
  }

  for (uint64_t c = 0; c < cycles; ++c) {
    if (llvm::Error err = sim.stepCycle(clkPort))
      return failFast(std::move(err));
    llvm::outs() << "cycle " << c << ": ";
    printOutputs(sim, llvm::outs());
  }
  return 0;
}
