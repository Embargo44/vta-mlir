// RUN: not %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: pad_top must be 0-15

module {
  vta.func @test() {
    vta.load.mov to(inp) sram(0) dram(0) y(1) x(1, 1) pad_top(16)
    vta.finish
  }
}
