// RUN: %vta-opt %s 2>&1 | %FileCheck %s

// CHECK-NOT: error:
// CHECK-NOT: warning:
// CHECK: vta.comp.nop {pop_store}

module {
  vta.func @test() {
    vta.comp.nop {pop_store}
    vta.finish
  }
}
