// RUN: not %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: load exceeds SRAM buffer bounds

module {
  vta.func @test() {
    vta.load.mov to(acc8) sram(65535) dram(0) y(1) x(1, 1)
    vta.finish
  }
}
