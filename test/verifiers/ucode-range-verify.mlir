// RUN: not %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: ucode dst index out of range

module {
  vta.func @test() {
    vta.ucode {Records = [[100000, 0, 0]]}
    vta.finish
  }
}
