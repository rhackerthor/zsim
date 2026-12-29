#include "zsim/Interpreter.h"
#include "zsim/MLIRParser.h"

#include "llvm/Support/Error.h"
#include "llvm/Support/raw_ostream.h"

#include <cassert>

static int failFast(llvm::Error err) {
  llvm::errs() << "[FAIL-FAST] " << llvm::toString(std::move(err)) << "\n";
  return 1;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    llvm::errs() << "Usage: " << argv[0] << " <top.mlir>\n";
    return 1;
  }

  auto graphOrErr = zsim::parseHwMlir(argv[1]);
  if (!graphOrErr)
    return failFast(graphOrErr.takeError());

  auto simOrErr = zsim::Interpreter::create(std::move(*graphOrErr));
  if (!simOrErr)
    return failFast(simOrErr.takeError());

  zsim::Interpreter &sim = *simOrErr;
  sim.dumpGraph(llvm::outs());

  llvm::outs() << "\nTruth table:\n";
  for (uint64_t a = 0; a <= 1; ++a) {
    for (uint64_t b = 0; b <= 1; ++b) {
      if (llvm::Error err = sim.setInput("a", a))
        return failFast(std::move(err));
      if (llvm::Error err = sim.setInput("b", b))
        return failFast(std::move(err));
      if (llvm::Error err = sim.evalComb())
        return failFast(std::move(err));

      auto fOrErr = sim.getOutput("f");
      if (!fOrErr)
        return failFast(fOrErr.takeError());

      llvm::outs() << "  a=" << a << ", b=" << b << " => f=" << *fOrErr << "\n";
      assert(*fOrErr == (a ^ b));
    }
  }
  llvm::outs() << "PASS\n";
  return 0;
}
