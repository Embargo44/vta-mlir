// RUN: %vta-opt %s --vta-check-dependancy 2>&1 | %FileCheck %s
// CHECK: LoadToCompute has 1 unconsumed token(s)

module {
  vta.func @unconsumed_signal() {
    vta.load.mov to(inp) sram(0) dram(0) y(1) x(1, 1) {push_comp}
    vta.finish
  }
}
