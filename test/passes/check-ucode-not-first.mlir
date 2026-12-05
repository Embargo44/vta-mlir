// RUN: not %vta-opt %s --vta-check-ucode 2>&1 | %FileCheck %s
// CHECK: first VTA op must be vta.ucode

module {
  vta.func @not_first() {
    vta.load.mov to(inp) sram(0) dram(0) y(1) x(1, 1)
    vta.ucode {Records = [[0, 0, 0]]}
    vta.finish
  }
}
