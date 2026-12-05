// RUN: not %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: dst factor out must be 0-127

module {
  vta.func @test() {
    vta.comp.mul uop(0, 1) iter(1, 1) dst(128, 0) src(0, 0)
    vta.finish
  }
}
