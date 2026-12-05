// RUN: not %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: src factor in must be 0-127

module {
  vta.func @test() {
    vta.comp.shf uop(0, 1) iter(1, 1) dst(0, 0) src(0, 128)
    vta.finish
  }
}
