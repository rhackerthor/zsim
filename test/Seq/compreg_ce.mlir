module {
  hw.module @reg_ce(in %clk_i1 : i1, in %rst : i1, in %ce : i1, in %d : i8,
                    out q : i8, out clk_out : i1) {
    %c0 = hw.constant 0 : i8
    %clk = seq.to_clock %clk_i1
    %clk_back = seq.from_clock %clk
    %r = seq.compreg.ce %d, %clk, %ce reset %rst, %c0 : i8
    hw.output %r, %clk_back : i8, i1
  }
}
