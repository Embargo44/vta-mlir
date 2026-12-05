// RUN: not %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: iter in must be 1-16383

module {
  vta.func @test() {
    vta.comp.gemm uop(0, 1) iter(1, 16384) acc(0, 0) inp(0, 0) wgt(0, 0)
    vta.finish
  }
}
