// RUN: not %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: uop begin must be <= uop end

module {
  vta.func @test() {
    vta.comp.rst uop(2, 1) iter(1, 1)
    vta.finish
  }
}
