// RUN: %vta-opt %s --vta-check-dependancy 2>&1 | %FileCheck %s
// CHECK-NOT: warning:
// CHECK-NOT: error:
// CHECK: vta.finish
// CHECK-NOT: warning:
// CHECK-NOT: error:

module {
  vta.func @balanced() {
    vta.load.mov to(inp) sram(0) dram(0) y(1) x(1, 1) {push_comp}
    vta.comp.nop {pop_load}
    vta.finish
  }
}
