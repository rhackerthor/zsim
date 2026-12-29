#include "zsim/Interpreter.h"
#include "zsim/MLIRParser.h"

#include "llvm/Support/FileSystem.h"
#include "llvm/Support/raw_ostream.h"

#include <gtest/gtest.h>

#include <string>

namespace {

std::string testFixture(llvm::StringRef relPath) {
  return (std::string(ZSIM_TEST_DIR) + "/" + relPath.str());
}

std::string generatedFixture(llvm::StringRef name) {
  return (std::string(ZSIM_GENERATED_MLIR_DIR) + "/" + name.str());
}

zsim::Interpreter loadSim(const std::string &path) {
  auto graphOrErr = zsim::parseHwMlir(path);
  EXPECT_TRUE(static_cast<bool>(graphOrErr))
      << (graphOrErr ? "" : llvm::toString(graphOrErr.takeError()));
  auto simOrErr = zsim::Interpreter::create(std::move(*graphOrErr));
  EXPECT_TRUE(static_cast<bool>(simOrErr))
      << (simOrErr ? "" : llvm::toString(simOrErr.takeError()));
  return std::move(*simOrErr);
}

TEST(CombTest, XorTruthTable) {
  auto sim = loadSim(testFixture("Comb/top.mlir"));
  for (uint64_t a = 0; a <= 1; ++a) {
    for (uint64_t b = 0; b <= 1; ++b) {
      ASSERT_FALSE(static_cast<bool>(sim.setInput("a", a)));
      ASSERT_FALSE(static_cast<bool>(sim.setInput("b", b)));
      ASSERT_FALSE(static_cast<bool>(sim.eval()));
      auto f = sim.getOutput("f");
      ASSERT_TRUE(static_cast<bool>(f));
      EXPECT_EQ(*f, a ^ b);
    }
  }
}

TEST(CombTest, AllCombOpsAndEdgeCases) {
  auto sim = loadSim(testFixture("Comb/comb_ops.mlir"));
  // a = -10 (0xF6 = 246), b = 3, sel = 1.
  ASSERT_FALSE(static_cast<bool>(sim.setInput("a", 0xF6)));
  ASSERT_FALSE(static_cast<bool>(sim.setInput("b", 3)));
  ASSERT_FALSE(static_cast<bool>(sim.setInput("sel", 1)));
  ASSERT_FALSE(static_cast<bool>(sim.eval()));

  EXPECT_EQ(*sim.getOutput("o_add"), 0xF9ULL);
  EXPECT_EQ(*sim.getOutput("o_sub"), 0xF3ULL);
  EXPECT_EQ(*sim.getOutput("o_mul"), (0xF6ULL * 3ULL) & 0xFFULL);
  EXPECT_EQ(*sim.getOutput("o_divu"), 246ULL / 3ULL);
  EXPECT_EQ(*sim.getOutput("o_divs"), static_cast<uint64_t>(-3) & 0xFFULL);
  EXPECT_EQ(*sim.getOutput("o_modu"), 246ULL % 3ULL);
  EXPECT_EQ(*sim.getOutput("o_mods"), static_cast<uint64_t>(-1) & 0xFFULL);
  EXPECT_EQ(*sim.getOutput("o_and"), 0xF6ULL & 3ULL);
  EXPECT_EQ(*sim.getOutput("o_or"), 0xF6ULL | 3ULL);
  EXPECT_EQ(*sim.getOutput("o_xor"), 0xF6ULL ^ 3ULL);
  EXPECT_EQ(*sim.getOutput("o_shl"), (0xF6ULL << 3) & 0xFFULL);
  EXPECT_EQ(*sim.getOutput("o_shru"), 0xF6ULL >> 3);
  EXPECT_EQ(*sim.getOutput("o_shrs"), 0xFEULL);
  EXPECT_EQ(*sim.getOutput("o_ult"), 0ULL);
  EXPECT_EQ(*sim.getOutput("o_slt"), 1ULL);
  EXPECT_EQ(*sim.getOutput("o_mux"), 0xF6ULL);
  EXPECT_EQ(*sim.getOutput("o_concat"), 0xF603ULL);
  EXPECT_EQ(*sim.getOutput("o_extract"), 0xFULL);
  EXPECT_EQ(*sim.getOutput("o_rep"), 0xAAULL);

  // Edge cases: div-by-zero and shift >= width.
  ASSERT_FALSE(static_cast<bool>(sim.setInput("b", 0)));
  ASSERT_FALSE(static_cast<bool>(sim.setInput("sel", 0)));
  ASSERT_FALSE(static_cast<bool>(sim.eval()));
  EXPECT_EQ(*sim.getOutput("o_divu"), 0ULL);
  EXPECT_EQ(*sim.getOutput("o_divs"), 0ULL);
  EXPECT_EQ(*sim.getOutput("o_modu"), 0ULL);
  EXPECT_EQ(*sim.getOutput("o_mods"), 0ULL);
  EXPECT_EQ(*sim.getOutput("o_mux"), 0ULL);

  ASSERT_FALSE(static_cast<bool>(sim.setInput("b", 12)));
  ASSERT_FALSE(static_cast<bool>(sim.eval()));
  EXPECT_EQ(*sim.getOutput("o_shl"), 0ULL);
  EXPECT_EQ(*sim.getOutput("o_shru"), 0ULL);
  EXPECT_EQ(*sim.getOutput("o_shrs"), 0xFFULL);
}

TEST(SeqTest, RunningLedSyncReset) {
  auto sim = loadSim(generatedFixture("light.mlir"));
  ASSERT_FALSE(static_cast<bool>(sim.setInput("rst", 1)));
  ASSERT_FALSE(static_cast<bool>(sim.stepCycle("clk")));
  EXPECT_EQ(*sim.getOutput("led"), 0x01ULL);

  ASSERT_FALSE(static_cast<bool>(sim.setInput("rst", 0)));
  // Rotates every 4 clock cycles (cnt: 0 -> 1 -> 2 -> 3 -> rotate).
  for (int rot = 0; rot < 10; ++rot) {
    uint64_t expected = 1ULL << (rot % 8);
    for (int sub = 0; sub < 4; ++sub) {
      EXPECT_EQ(*sim.getOutput("led"), expected);
      ASSERT_FALSE(static_cast<bool>(sim.stepCycle("clk")));
    }
  }
}

TEST(SeqTest, RunningLedAsyncReset) {
  auto sim = loadSim(generatedFixture("light_async.mlir"));
  // Assert async reset while clk stays 0; led must reset immediately.
  ASSERT_FALSE(static_cast<bool>(sim.setInput("clk", 0)));
  ASSERT_FALSE(static_cast<bool>(sim.setInput("rst", 1)));
  ASSERT_FALSE(static_cast<bool>(sim.eval()));
  EXPECT_EQ(*sim.getOutput("led"), 0x01ULL);

  ASSERT_FALSE(static_cast<bool>(sim.setInput("rst", 0)));
  ASSERT_FALSE(static_cast<bool>(sim.eval()));
  for (int i = 1; i <= 8; ++i) {
    ASSERT_FALSE(static_cast<bool>(sim.stepCycle("clk")));
    EXPECT_EQ(*sim.getOutput("led"), 1ULL << (i % 8));
  }

  // Mid-cycle async reset while clk == 0.
  ASSERT_FALSE(static_cast<bool>(sim.stepCycle("clk")));
  EXPECT_EQ(*sim.getOutput("led"), 0x02ULL);
  ASSERT_FALSE(static_cast<bool>(sim.setInput("clk", 0)));
  ASSERT_FALSE(static_cast<bool>(sim.setInput("rst", 1)));
  ASSERT_FALSE(static_cast<bool>(sim.eval()));
  EXPECT_EQ(*sim.getOutput("led"), 0x01ULL);
}

TEST(SeqTest, CompRegClockEnableAndClockCast) {
  auto sim = loadSim(testFixture("Seq/compreg_ce.mlir"));
  ASSERT_FALSE(static_cast<bool>(sim.setInput("rst", 1)));
  ASSERT_FALSE(static_cast<bool>(sim.setInput("ce", 0)));
  ASSERT_FALSE(static_cast<bool>(sim.setInput("d", 0x42)));
  ASSERT_FALSE(static_cast<bool>(sim.stepCycle("clk_i1")));
  EXPECT_EQ(*sim.getOutput("q"), 0ULL);
  EXPECT_EQ(*sim.getOutput("clk_out"), 1ULL);

  // Release reset with ce = 0: register holds 0.
  ASSERT_FALSE(static_cast<bool>(sim.setInput("rst", 0)));
  ASSERT_FALSE(static_cast<bool>(sim.stepCycle("clk_i1")));
  EXPECT_EQ(*sim.getOutput("q"), 0ULL);

  // Enable ce = 1: register captures 0x42.
  ASSERT_FALSE(static_cast<bool>(sim.setInput("ce", 1)));
  ASSERT_FALSE(static_cast<bool>(sim.stepCycle("clk_i1")));
  EXPECT_EQ(*sim.getOutput("q"), 0x42ULL);
}

TEST(SeqTest, MultiClockAndDerivedClock) {
  auto sim = loadSim(generatedFixture("multi_clk.mlir"));
  ASSERT_FALSE(static_cast<bool>(sim.setInput("rst", 1)));
  ASSERT_FALSE(static_cast<bool>(sim.eval()));
  EXPECT_EQ(*sim.getOutput("cnt_a"), 0ULL);
  EXPECT_EQ(*sim.getOutput("cnt_b"), 0ULL);
  EXPECT_EQ(*sim.getOutput("cnt_div"), 0ULL);

  ASSERT_FALSE(static_cast<bool>(sim.setInput("rst", 0)));
  ASSERT_FALSE(static_cast<bool>(sim.eval()));

  // Tick clk_a 4 times (div_clk rises on cycles 1 and 3 -> cnt_div == 2).
  for (int i = 0; i < 4; ++i)
    ASSERT_FALSE(static_cast<bool>(sim.stepCycle("clk_a")));
  EXPECT_EQ(*sim.getOutput("cnt_a"), 4ULL);
  EXPECT_EQ(*sim.getOutput("cnt_b"), 0ULL);
  EXPECT_EQ(*sim.getOutput("cnt_div"), 2ULL);

  // Tick clk_b 3 times independently.
  for (int i = 0; i < 3; ++i)
    ASSERT_FALSE(static_cast<bool>(sim.stepCycle("clk_b")));
  EXPECT_EQ(*sim.getOutput("cnt_a"), 4ULL);
  EXPECT_EQ(*sim.getOutput("cnt_b"), 3ULL);
  EXPECT_EQ(*sim.getOutput("cnt_div"), 2ULL);
}

TEST(FailFastTest, CombLoopAndWidthOver64) {
  auto writeTempAndParse = [](llvm::StringRef content) {
    llvm::SmallString<128> path;
    std::error_code ec =
        llvm::sys::fs::createTemporaryFile("zsim_test", "mlir", path);
    EXPECT_FALSE(ec);
    {
      llvm::raw_fd_ostream os(path, ec);
      EXPECT_FALSE(ec);
      os << content;
    }
    auto res = zsim::parseHwMlir(path.str().str());
    EXPECT_FALSE(llvm::sys::fs::remove(path));
    return res;
  };

  auto loopRes = writeTempAndParse(
      "module {\n"
      "  hw.module @top(in %a : i1, in %b : i1, out f : i1) {\n"
      "    %0 = comb.xor %1, %a : i1\n"
      "    %1 = comb.xor %0, %b : i1\n"
      "    hw.output %0 : i1\n"
      "  }\n"
      "}\n");
  ASSERT_FALSE(static_cast<bool>(loopRes));
  EXPECT_NE(llvm::toString(loopRes.takeError()).find("Combinational loop"),
            std::string::npos);

  auto wideRes = writeTempAndParse(
      "module {\n"
      "  hw.module @top(in %a : i65, in %b : i65, out f : i65) {\n"
      "    %0 = comb.xor %a, %b : i65\n"
      "    hw.output %0 : i65\n"
      "  }\n"
      "}\n");
  ASSERT_FALSE(static_cast<bool>(wideRes));
  EXPECT_NE(llvm::toString(wideRes.takeError()).find("Bit width > 64"),
            std::string::npos);
}

} // namespace
