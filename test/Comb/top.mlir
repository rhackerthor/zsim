module {
  hw.module @top(in %a : i1, in %b : i1, out f : i1) {
    %0 = comb.xor %a, %b : i1
    hw.output %0 : i1
  }
}
