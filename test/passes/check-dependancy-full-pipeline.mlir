// RUN: %vta-opt %s --vta-check-dependancy 2>&1 | %FileCheck %s
// load -> compute -> store -> compute, every queue balanced.
// CHECK-NOT: warning:
// CHECK-NOT: error:
// CHECK: vta.finish
// CHECK-NOT: warning:
// CHECK-NOT: error:

module {
  vta.func @full_pipeline() {
    vta.ucode {Records = [[0, 0, 0]]}
    vta.load.mov to(inp) sram(0) dram(4096) y(1) x(1, 1)
    vta.load.mov to(wgt) sram(0) dram(512) y(1) x(1, 1) {push_comp}
    vta.comp.rst uop(0, 1) iter(1, 1) {pop_load}
    vta.comp.gemm uop(0, 1) iter(1, 1) acc(0, 0) inp(0, 0) wgt(0, 0) {push_store}
    vta.store.mov sram(0) dram(16384) x(1) {pop_comp, push_comp}
    vta.comp.nop {pop_store}
    vta.finish
  }
}
