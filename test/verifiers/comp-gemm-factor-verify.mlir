// RUN: not %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: wgt factor out must be 0-127

module {
  vta.func @test() {
    vta.comp.gemm uop(0, 1) iter(1, 1) acc(0, 0) inp(0, 0) wgt(128, 0)
    vta.finish
  }
}
