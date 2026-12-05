// RUN: not %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: acc factor out must be 0-127

module {
  vta.func @test() {
    vta.comp.rst uop(0, 1) iter(2, 1) acc(128, 0)
    vta.finish
  }
}
