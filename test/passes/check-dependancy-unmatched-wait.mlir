// RUN: %vta-opt %s --vta-check-dependancy 2>&1 | %FileCheck %s
// CHECK: execution cannot reach vta.finish
// A wait with no earlier signal only warns: the counter never goes negative, so the pass still succeeds.

module {
  vta.func @unmatched_wait() {
    vta.comp.nop {pop_load}
    vta.finish
  }
}
