module {
  hw.module @comb_ops(
      in %a : i8, in %b : i8, in %sel : i1,
      out o_add : i8, out o_sub : i8, out o_mul : i8,
      out o_divu : i8, out o_divs : i8, out o_modu : i8, out o_mods : i8,
      out o_and : i8, out o_or : i8, out o_xor : i8,
      out o_shl : i8, out o_shru : i8, out o_shrs : i8,
      out o_ult : i1, out o_slt : i1, out o_mux : i8,
      out o_concat : i16, out o_extract : i4, out o_rep : i8) {
    %add = comb.add %a, %b : i8
    %sub = comb.sub %a, %b : i8
    %mul = comb.mul %a, %b : i8
    %divu = comb.divu %a, %b : i8
    %divs = comb.divs %a, %b : i8
    %modu = comb.modu %a, %b : i8
    %mods = comb.mods %a, %b : i8
    %andv = comb.and %a, %b : i8
    %orv = comb.or %a, %b : i8
    %xorv = comb.xor %a, %b : i8
    %shl = comb.shl %a, %b : i8
    %shru = comb.shru %a, %b : i8
    %shrs = comb.shrs %a, %b : i8
    %ult = comb.icmp ult %a, %b : i8
    %slt = comb.icmp slt %a, %b : i8
    %mux = comb.mux %sel, %a, %b : i8
    %cat = comb.concat %a, %b : i8, i8
    %ext = comb.extract %a from 4 : (i8) -> i4
    %lo2 = comb.extract %a from 0 : (i8) -> i2
    %rep = comb.replicate %lo2 : (i2) -> i8
    hw.output %add, %sub, %mul, %divu, %divs, %modu, %mods, %andv, %orv, %xorv,
              %shl, %shru, %shrs, %ult, %slt, %mux, %cat, %ext, %rep
              : i8, i8, i8, i8, i8, i8, i8, i8, i8, i8,
                i8, i8, i8, i1, i1, i8, i16, i4, i8
  }
}
