// RUN: %vta-opt %s --vta-transform-general-structure | %FileCheck %s

module {
  vta.func @move() {
    vta.load.mov to(inp) sram(0) dram(0) y(1) x(1, 1)
    vta.ucode {Records = [[0, 0, 0]]}
    vta.finish
  }
}
// CHECK: vta.ucode
// CHECK-NEXT: vta.load.mov to(uop)
// CHECK-NEXT: vta.load.mov to(inp)
// CHECK-NEXT: vta.finish
