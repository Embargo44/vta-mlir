// RUN: %vta-opt %s --vta-check-dependancy 2>&1 | %FileCheck %s
// CHECK: no dependency flags set anywhere

module {
  vta.func @no_flags() {
    vta.load.mov to(inp) sram(0) dram(0) y(1) x(1, 1)
    vta.finish
  }
}
