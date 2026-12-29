module multi_clk(
  input clk_a,
  input clk_b,
  input rst,
  output reg [7:0] cnt_a,
  output reg [7:0] cnt_b,
  output reg [7:0] cnt_div
);
  reg div_clk;

  always @(posedge clk_a or posedge rst) begin
    if (rst) begin
      cnt_a <= 8'd0;
      div_clk <= 1'b0;
    end else begin
      cnt_a <= cnt_a + 8'd1;
      div_clk <= ~div_clk;
    end
  end

  always @(posedge clk_b or posedge rst) begin
    if (rst)
      cnt_b <= 8'd0;
    else
      cnt_b <= cnt_b + 8'd1;
  end

  always @(posedge div_clk or posedge rst) begin
    if (rst)
      cnt_div <= 8'd0;
    else
      cnt_div <= cnt_div + 8'd1;
  end
endmodule
