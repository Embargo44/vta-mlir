// RUN: %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: warning: load has zero size

module {
  vta.func @test() {
    vta.load.mov to(inp) sram(0) dram(0) y(0) x(1, 1)
    vta.finish
  }
}
