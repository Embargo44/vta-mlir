add_mlir_dialect(VTAOps vta)
add_mlir_doc(VTADialect VTADialect VTA/ -gen-dialect-doc)
add_mlir_doc(VTAOps VTAOps VTA/ -gen-op-doc)

set(LLVM_TARGET_DEFINITIONS VTAInterfaces.td)
mlir_tablegen(VTAInterfaces.h.inc -gen-op-interface-decls)
mlir_tablegen(VTAInterfaces.cpp.inc -gen-op-interface-defs)
add_public_tablegen_target(MLIRVTAInterfacesIncGen)

set(LLVM_TARGET_DEFINITIONS VTAOps.td)
mlir_tablegen(VTAPasses.h.inc -gen-pass-decls -name VTA)
add_public_tablegen_target(MLIRVTAPassIncGen)

# Enum attributes (BufId for vta.load.mov to(...)). Every enum defined in VTAOps.td lands here.
set(LLVM_TARGET_DEFINITIONS VTAOps.td)
mlir_tablegen(VTAEnums.h.inc -gen-enum-decls)
mlir_tablegen(VTAEnums.cpp.inc -gen-enum-defs)
add_public_tablegen_target(MLIRVTAEnumsIncGen)