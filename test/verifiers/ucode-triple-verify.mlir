// RUN: not %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: each record must be a triple (dst, src, wgt)

module {
  vta.func @test() {
    vta.ucode {Records = [[0, 0]]}
    vta.finish
  }
}
