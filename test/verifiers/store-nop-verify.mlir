// RUN: %vta-opt %s 2>&1 | %FileCheck %s

// CHECK-NOT: error:
// CHECK-NOT: warning:
// CHECK: vta.store.nop {pop_comp}

module {
  vta.func @test() {
    vta.store.nop {pop_comp}
    vta.finish
  }
}
