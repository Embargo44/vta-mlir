// RUN: not %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: store exceeds SRAM buffer bounds

module {
  vta.func @test() {
    vta.store.mov sram(65535) dram(0) x(1)
    vta.finish
  }
}
