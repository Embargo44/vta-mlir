// RUN: %vta-opt %s 2>&1 | %FileCheck %s

// CHECK-NOT: error:
// CHECK-NOT: warning:
// CHECK: vta.load.nop {push_comp}

module {
  vta.func @test() {
    vta.load.nop {push_comp}
    vta.finish
  }
}
