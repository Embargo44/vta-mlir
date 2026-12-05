// RUN: %vta-opt %s --vta-check-ucode | %FileCheck %s

module {
  vta.func @valid() {
    vta.ucode {Records = [[0, 0, 0]]}
    vta.comp.gemm uop(0, 1) iter(1, 1) acc(0, 0) inp(0, 0) wgt(0, 0)
    vta.finish
  }
}
// CHECK: vta.ucode
// CHECK: vta.comp.gemm
// CHECK: vta.finish
