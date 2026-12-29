#include "zsim/Interpreter.h"
#include "zsim/MLIRParser.h"

#include "Vlight.h"
#include "Vlight_async.h"
#include "Vmulti_clk.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <string>

namespace {

zsim::Interpreter loadGeneratedMlir(llvm::StringRef fileName) {
  std::string path =
      std::string(ZSIM_GENERATED_MLIR_DIR) + "/" + fileName.str();
  auto graphOrErr = zsim::parseHwMlir(path);
  EXPECT_TRUE(static_cast<bool>(graphOrErr))
      << (graphOrErr ? "" : llvm::toString(graphOrErr.takeError()));
  auto simOrErr = zsim::Interpreter::create(std::move(*graphOrErr));
  EXPECT_TRUE(static_cast<bool>(simOrErr))
      << (simOrErr ? "" : llvm::toString(simOrErr.takeError()));
  return std::move(*simOrErr);
}

TEST(Difftest, SyncRunningLedMatchesVerilator) {
  auto sim = loadGeneratedMlir("light.mlir");
  auto dut = std::make_unique<Vlight>();

  auto clkId = *sim.findInput("clk");
  auto rstId = *sim.findInput("rst");
  auto ledId = *sim.findOutput("led");

  auto stepBoth = [&](uint8_t clk, uint8_t rst) {
    dut->clk = clk;
    dut->rst = rst;
    dut->eval();

    sim.setInput(clkId, clk);
    sim.setInput(rstId, rst);
    ASSERT_FALSE(static_cast<bool>(sim.eval()));
  };

  // Reset pulse to align both simulators.
  stepBoth(0, 1);
  stepBoth(1, 1);
  EXPECT_EQ(sim.getOutput(ledId), static_cast<uint64_t>(dut->led));

  // Lock-step 250 cycles including mid-run synchronous resets.
  for (int cycle = 0; cycle < 250; ++cycle) {
    uint8_t rst = (cycle == 60 || cycle == 150) ? 1 : 0;
    stepBoth(0, rst);
    ASSERT_EQ(sim.getOutput(ledId), static_cast<uint64_t>(dut->led))
        << "Mismatch on clk=0 at cycle " << cycle;
    stepBoth(1, rst);
    ASSERT_EQ(sim.getOutput(ledId), static_cast<uint64_t>(dut->led))
        << "Mismatch on clk=1 at cycle " << cycle;
  }
}

TEST(Difftest, AsyncRunningLedMatchesVerilator) {
  auto sim = loadGeneratedMlir("light_async.mlir");
  auto dut = std::make_unique<Vlight_async>();

  auto clkId = *sim.findInput("clk");
  auto rstId = *sim.findInput("rst");
  auto ledId = *sim.findOutput("led");

  auto stepBoth = [&](uint8_t clk, uint8_t rst) {
    dut->clk = clk;
    dut->rst = rst;
    dut->eval();

    sim.setInput(clkId, clk);
    sim.setInput(rstId, rst);
    ASSERT_FALSE(static_cast<bool>(sim.eval()));
  };

  // Initialize quiescent state first so Verilator observes posedge rst (0 ->
  // 1).
  stepBoth(0, 0);
  stepBoth(0, 1);
  EXPECT_EQ(sim.getOutput(ledId), static_cast<uint64_t>(dut->led));
  stepBoth(0, 0);
  EXPECT_EQ(sim.getOutput(ledId), static_cast<uint64_t>(dut->led));

  for (int cycle = 0; cycle < 200; ++cycle) {
    // Trigger mid-cycle async reset while clk == 0 on selected cycles.
    if (cycle == 37 || cycle == 113) {
      stepBoth(0, 1);
      ASSERT_EQ(sim.getOutput(ledId), static_cast<uint64_t>(dut->led))
          << "Async reset mismatch at cycle " << cycle;
      stepBoth(0, 0);
      ASSERT_EQ(sim.getOutput(ledId), static_cast<uint64_t>(dut->led));
    }
    stepBoth(1, 0);
    ASSERT_EQ(sim.getOutput(ledId), static_cast<uint64_t>(dut->led))
        << "Mismatch on clk=1 at cycle " << cycle;
    stepBoth(0, 0);
    ASSERT_EQ(sim.getOutput(ledId), static_cast<uint64_t>(dut->led))
        << "Mismatch on clk=0 at cycle " << cycle;
  }
}

TEST(Difftest, MultiClockAndDerivedClockMatchesVerilator) {
  auto sim = loadGeneratedMlir("multi_clk.mlir");
  auto dut = std::make_unique<Vmulti_clk>();

  auto clkAId = *sim.findInput("clk_a");
  auto clkBId = *sim.findInput("clk_b");
  auto rstId = *sim.findInput("rst");
  auto cntAId = *sim.findOutput("cnt_a");
  auto cntBId = *sim.findOutput("cnt_b");
  auto cntDivId = *sim.findOutput("cnt_div");

  auto stepBoth = [&](uint8_t clkA, uint8_t clkB, uint8_t rst) {
    dut->clk_a = clkA;
    dut->clk_b = clkB;
    dut->rst = rst;
    dut->eval();

    sim.setInput(clkAId, clkA);
    sim.setInput(clkBId, clkB);
    sim.setInput(rstId, rst);
    ASSERT_FALSE(static_cast<bool>(sim.eval()));
  };

  stepBoth(0, 0, 0);
  stepBoth(0, 0, 1);
  stepBoth(0, 0, 0);

  uint8_t clkA = 0;
  uint8_t clkB = 0;
  for (int step = 0; step < 300; ++step) {
    if (step % 2 == 0)
      clkA ^= 1;
    if (step % 3 == 0)
      clkB ^= 1;
    uint8_t rst = (step == 125) ? 1 : 0;
    stepBoth(clkA, clkB, rst);
    ASSERT_EQ(sim.getOutput(cntAId), static_cast<uint64_t>(dut->cnt_a))
        << "cnt_a mismatch at step " << step;
    ASSERT_EQ(sim.getOutput(cntBId), static_cast<uint64_t>(dut->cnt_b))
        << "cnt_b mismatch at step " << step;
    ASSERT_EQ(sim.getOutput(cntDivId), static_cast<uint64_t>(dut->cnt_div))
        << "cnt_div mismatch at step " << step;
  }
}

} // namespace
