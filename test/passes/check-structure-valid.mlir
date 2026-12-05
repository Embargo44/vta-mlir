// RUN: %vta-opt %s --vta-check-structure | %FileCheck %s

module {
  vta.func @valid() {
    vta.ucode {Records = [[0, 0, 0]]}
    vta.load.mov to(inp) sram(0) dram(0) y(1) x(1, 1)
    vta.finish
  }
}
// CHECK: vta.func @valid
// CHECK: vta.load.mov to(inp)
// CHECK: vta.finish
