// RUN: %vta-opt %s 2>&1 | %FileCheck %s

// CHECK-NOT: error:
// CHECK-NOT: warning:
// CHECK: vta.comp.add uop(0, 1) iter(1, 1) dst(0, 0) src(0, 0)
// CHECK: vta.comp.max uop(0, 1) iter(1, 1) dst(0, 0) src(0, 0) imm(%{{.*}})
// CHECK: vta.comp.shf uop(0, 1) iter(1, 1) dst(0, 0) src(0, 0) imm(%{{.*}}) {push_store}

module {
  vta.func @test() {
    %zero = arith.constant 0 : i16
    %eight = arith.constant 8 : i16
    vta.comp.add uop(0, 1) iter(1, 1) dst(0, 0) src(0, 0)
    vta.comp.max uop(0, 1) iter(1, 1) dst(0, 0) src(0, 0) imm(%zero)
    vta.comp.shf uop(0, 1) iter(1, 1) dst(0, 0) src(0, 0) imm(%eight) {push_store}
    vta.finish
  }
}
