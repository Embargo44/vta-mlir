// RUN: %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: warning: store has zero size

module {
  vta.func @test() {
    vta.store.mov sram(0) dram(0) x(0)
    vta.finish
  }
}
