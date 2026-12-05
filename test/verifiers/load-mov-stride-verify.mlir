// RUN: %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: warning: stride is smaller than x; rows overlap in DRAM

module {
  vta.func @test() {
    vta.load.mov to(inp) sram(0) dram(0) y(2) x(4, 2)
    vta.finish
  }
}
