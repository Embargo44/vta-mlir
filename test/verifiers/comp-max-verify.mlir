// RUN: not %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: iter out must be 1-16383

module {
  vta.func @test() {
    vta.comp.max uop(0, 1) iter(0, 1) dst(0, 0) src(0, 0)
    vta.finish
  }
}
