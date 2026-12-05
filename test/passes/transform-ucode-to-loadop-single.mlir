// RUN: %vta-opt %s --vta-transform-ucode-to-loadop | %FileCheck %s

module {
  vta.func @single() {
    vta.ucode {Records = [[0, 0, 0], [1, 1, 1]]}
    vta.finish
  }
}
// CHECK: vta.ucode
// CHECK-NEXT: vta.load.mov to(uop) sram(0) dram(0) y(1)
// CHECK-SAME: x(2, 2)
// CHECK-NEXT: vta.finish
