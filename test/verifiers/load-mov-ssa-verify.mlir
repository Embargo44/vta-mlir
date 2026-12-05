// RUN: not %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: must be defined by an integer arith.constant

module {
  vta.func @test() {
    %a = arith.constant 1 : i16
    %b = arith.addi %a, %a : i16
    vta.load.mov to(inp) sram(%b) dram(0) y(1) x(1, 1)
    vta.finish
  }
}
