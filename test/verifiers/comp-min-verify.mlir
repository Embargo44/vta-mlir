// RUN: not %vta-opt %s 2>&1 | %FileCheck %s

// CHECK: uop begin must be 0-127

module {
  vta.func @test() {
    vta.comp.min uop(128, 129) iter(1, 1) dst(0, 0) src(0, 0)
    vta.finish
  }
}
