module light(
  input clk,
  input rst,
  output reg [7:0] led
);
  reg [3:0] cnt;

  always @(posedge clk) begin
    if (rst) begin
      led <= 8'b0000_0001;
      cnt <= 4'd0;
    end else if (cnt == 4'd3) begin
      led <= {led[6:0], led[7]};
      cnt <= 4'd0;
    end else begin
      cnt <= cnt + 4'd1;
    end
  end
endmodule
