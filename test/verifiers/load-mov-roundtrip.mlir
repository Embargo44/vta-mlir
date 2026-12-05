// RUN: %vta-opt %s 2>&1 | %FileCheck %s

// CHECK-NOT: error:
// CHECK-NOT: warning:
// CHECK: vta.load.mov to(uop) sram(0) dram(0) y(1) x(1, 1)
// CHECK: vta.load.mov to(wgt) sram(0) dram(0) y(1) x(1, 1) {push_comp}
// CHECK: vta.load.mov to(inp) sram({{ ?}}%{{.*}}) dram(0) y(1) x(1, 1) pad_top(1) pad_lft(2)
// CHECK: vta.load.mov to(acc32) sram(0) dram(0) y(1) x(1, 1) {pop_comp}
// CHECK: vta.load.mov to(acc8) sram(0) dram(0) y(1) x(1, 1)

module {
  vta.func @test() {
    %c = arith.constant 4 : i16
    vta.load.mov to(uop) sram(0) dram(0) y(1) x(1, 1)
    vta.load.mov to(wgt) sram(0) dram(0) y(1) x(1, 1) {push_comp}
    vta.load.mov to(inp) sram(%c) dram(0) y(1) x(1, 1) pad_top(1) pad_lft(2)
    vta.load.mov to(acc32) sram(0) dram(0) y(1) x(1, 1) {pop_comp}
    vta.load.mov to(acc8) sram(0) dram(0) y(1) x(1, 1)
    vta.finish
  }
}