// RUN: %vta-opt %s 2>&1 | %FileCheck %s

// CHECK-NOT: error:
// CHECK-NOT: warning:
// CHECK: vta.comp.rst uop(0, 0) iter(1, 1)
// CHECK: vta.comp.rst uop(0, 1) iter(4, 1) acc(1, 0) {pop_load}

module {
  vta.func @test() {
    vta.comp.rst uop(0, 0) iter(1, 1)
    vta.comp.rst uop(0, 1) iter(4, 1) acc(1, 0) {pop_load}
    vta.finish
  }
}
