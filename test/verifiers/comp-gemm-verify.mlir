// RUN: not %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: uop range must not be empty (end must be > begin)

module {
  vta.func @test() {
    vta.comp.gemm uop(0, 0) iter(1, 1) acc(0, 0) inp(0, 0) wgt(0, 0)
    vta.finish
  }
}
