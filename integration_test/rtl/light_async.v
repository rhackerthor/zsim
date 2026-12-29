module light_async(
  input clk,
  input rst,
  output reg [7:0] led
);
  always @(posedge clk or posedge rst) begin
    if (rst)
      led <= 8'b0000_0001;
    else
      led <= {led[6:0], led[7]};
  end
endmodule
