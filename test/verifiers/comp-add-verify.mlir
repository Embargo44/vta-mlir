// RUN: not %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: uop range must not be empty (end must be > begin)

module {
  vta.func @test() {
    vta.comp.add uop(1, 1) iter(1, 1) dst(0, 0) src(0, 0)
    vta.finish
  }
}
