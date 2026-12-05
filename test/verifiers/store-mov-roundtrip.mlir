// RUN: %vta-opt %s 2>&1 | %FileCheck %s

// CHECK-NOT: error:
// CHECK-NOT: warning:
// CHECK: vta.store.mov sram(0) dram(16384) x(1)
// CHECK: vta.store.mov sram(0) dram(16384) y(2) x(4, 8) {pop_comp, push_comp}

module {
  vta.func @test() {
    vta.store.mov sram(0) dram(16384) x(1)
    vta.store.mov sram(0) dram(16384) y(2) x(4, 8) {pop_comp, push_comp}
    vta.finish
  }
}
