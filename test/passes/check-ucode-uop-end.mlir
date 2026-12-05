// RUN: not %vta-opt %s --vta-check-ucode 2>&1 | %FileCheck %s
// CHECK: UopEnd exceeds ucode record count

module {
  vta.func @out_of_range() {
    vta.ucode {Records = [[0, 0, 0]]}
    vta.comp.gemm uop(0, 2) iter(1, 1) acc(0, 0) inp(0, 0) wgt(0, 0)
    vta.finish
  }
}
