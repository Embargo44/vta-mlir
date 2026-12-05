
//======================================================================================================================// 
//                                           TABLEGEN SOURCE                                                            //
//======================================================================================================================//


//Generates VTAOps.h.inc, VTAOps.cpp.inc, VTAOpsDialect.h.inc/cpp.inc, VTAOpsTypes.h.inc/cpp.inc, VTAPasses.h.inc (see add_mlir_dialect in include/VTA/CMakeLists.txt).
//Also VTAEnums.h.inc/cpp.inc for the enum attributes (BufId), see include/VTA/CMakeLists.txt.
#ifndef VTA_OPS
#define VTA_OPS

//file incuding the defs for the op interfaces
include "VTA/VTAInterfaces.td"

include "mlir/Interfaces/InferTypeOpInterface.td"
include "mlir/Interfaces/SideEffectInterfaces.td"
include "mlir/IR/OpBase.td"
include "mlir/IR/EnumAttr.td"
include "mlir/IR/SymbolInterfaces.td"
include "mlir/Pass/PassBase.td"



//Must match add_mlir_dialect(VTAOps vta) in include/VTA/CMakeLists.txt.
def VTADialect : Dialect {
    let name = "vta";
    let cppNamespace = "::mlir::vta";
    let emitAccessorPrefix = kEmitAccessorPrefix_Prefixed;
}

//Base class all VTA Ops inherit from.
//Requires vta.func as parent — parser rejects VTA ops outside a function.
class VTA_Op<string mnemonic, list<Trait> traits = []>
    : Op<VTADialect, mnemonic, traits # [HasParent<"FuncOp">]>;

//Base class for VTA structural ops (containers, not instructions).
//Doesn't require a parent, so FuncOp can use it.
class VTA_StructuralOp<string mnemonic, list<Trait> traits = []>
    : Op<VTADialect, mnemonic, traits>;



// --- NEW BASE CLASSES FOR INTERFACES ---

class VTA_Load_Op<string mnemonic, list<Trait> traits = []>
    : VTA_Op<mnemonic, !listconcat(traits, [VTA_LoadOpInterface])>;

class VTA_Store_Op<string mnemonic, list<Trait> traits = []>
    : VTA_Op<mnemonic, !listconcat(traits, [VTA_StoreOpInterface])>;

class VTA_Gemm_Op<string mnemonic, list<Trait> traits = []>
    : VTA_Op<mnemonic, !listconcat(traits, [VTA_GemmOpInterface])>;

class VTA_Alu_Op<string mnemonic, list<Trait> traits = []>
    : VTA_Op<mnemonic, !listconcat(traits, [VTA_AluOpInterface])>;




//Top-level container. Holds one block of VTA instructions.
def FuncOp : VTA_StructuralOp<"func", [
    IsolatedFromAbove,
    SingleBlock,
    Symbol
]> {
    let arguments = (ins SymbolNameAttr:$sym_name);
    let regions = (region SizedRegion<1>:$body);
    let assemblyFormat = [{
        $sym_name `(` attr-dict `)` $body
    }];
    let hasVerifier = 1;
}


//Verifiers in - lib/VTA/VTAOps.cpp 
//Serializers in vta-translate/vta-translate.cpp.






def FinishOp : VTA_Op<"finish", [Terminator]> {
    let arguments = (ins);
    let results = (outs);
    let assemblyFormat = "attr-dict";
    
}


def UcodeOp : VTA_Op<"ucode"> {
    let arguments = (ins ArrayAttr:$Records);

    let results = (outs);

    let assemblyFormat = "attr-dict";

    let hasVerifier=1;
}



/////////////////////////////////////////////////////////////////////////////////////////////////////////
//                                         LOAD OP CUSTOM
////////////////////////////////////////////////////////////////////////////////////////////////////////

// Syntax overview (cosmetic layer over the same interfaces):
//   <x|%>  = literal or arith.constant SSA value.   <n> = literal only.   [ ... ] = optional.
//   Fields that make no sense for an op are not attributes: their interface getter returns a fixed value.
//   Flags are unit attributes in { }: present = set, absent = clear.

// Buffer selected by vta.load.mov to(...). 
// Values are the hardware memory-type IDs (4 = OUT is used only by stores).
def VTA_BufId : I32EnumAttr<"BufId", "VTA on-chip buffer", [
    I32EnumAttrCase<"uop",   0>,
    I32EnumAttrCase<"wgt",   1>,
    I32EnumAttrCase<"inp",   2>,
    I32EnumAttrCase<"acc32", 3>,
    I32EnumAttrCase<"acc8",  5>
]> {
    let cppNamespace = "::mlir::vta";
}

//======================================================================================================================
// LOAD OPERATIONS
//======================================================================================================================

// LOAD MOV:  DRAM -> SRAM
// vta.load.mov to(bufid) sram(<x|%>) dram(<x|%>) y(<x|%>) x(<x|%>, <x|%>) [pad_top(<n>)] [pad_bot(<n>)] [pad_lft(<n>)] [pad_rgt(<n>)] {pop_comp, push_comp}
// Pads are literal only (no SSA), absent = 0.
// Flags map to the next-bits (pop_comp = PopNextDep, push_comp = PushNextDep), also for uop/acc32/acc8.
def LoadMovOp : VTA_Load_Op<"load.mov", [AttrSizedOperandSegments]> {
    let arguments = (ins
        VTA_BufId:$to,
        UnitAttr:$pop_comp,
        UnitAttr:$push_comp,

        Optional<I16>:$SramBaseOperand,
        OptionalAttr<I16Attr>:$SramBase,
        Optional<I32>:$DramBaseOperand,
        OptionalAttr<I32Attr>:$DramBase,
        Optional<I16>:$YSizeOperand,
        OptionalAttr<I16Attr>:$YSize,
        Optional<I16>:$XSizeOperand,
        OptionalAttr<I16Attr>:$XSize,
        Optional<I16>:$XStrideOperand,
        OptionalAttr<I16Attr>:$XStride,
        OptionalAttr<I8Attr>:$YPad0,
        OptionalAttr<I8Attr>:$YPad1,
        OptionalAttr<I8Attr>:$XPad0,
        OptionalAttr<I8Attr>:$XPad1
    );

    let extraClassDeclaration = [{
        uint8_t getOpcode() { return VTA_OPCODE_LOAD; }
        uint8_t getMemoryType() { return static_cast<uint8_t>(getTo()); }

        bool getPopPrevDep()  { return false; }
        bool getPushPrevDep() { return false; }
        bool getPopNextDep()  { return getPopComp(); }
        bool getPushNextDep() { return getPushComp(); }
    }];

    let results = (outs);

    let assemblyFormat = [{
        `to` `(` $to `)`
        `sram` `(` ($SramBase^):($SramBaseOperand)? `)`
        `dram` `(` ($DramBase^):($DramBaseOperand)? `)`
        `y` `(` ($YSize^):($YSizeOperand)? `)`
        `x` `(` ($XSize^):($XSizeOperand)? `,` ($XStride^):($XStrideOperand)? `)`
        (`pad_top` `(` $YPad0^ `)`)?
        (`pad_bot` `(` $YPad1^ `)`)?
        (`pad_lft` `(` $XPad0^ `)`)?
        (`pad_rgt` `(` $XPad1^ `)`)?
        attr-dict
    }];

    let hasVerifier = 1;
}

// LOAD NO-OP:  only passes a token on the load module.
// vta.load.nop {pop_comp, push_comp}
// Every field is fixed. Memory type is inp so the instruction is dispatched to the load module.
def LoadNopOp : VTA_Load_Op<"load.nop"> {
    let arguments = (ins
        UnitAttr:$pop_comp,
        UnitAttr:$push_comp
    );

    let extraClassDeclaration = [{
        uint8_t getOpcode() { return VTA_OPCODE_LOAD; }
        uint8_t getMemoryType() { return 2; }

        bool getPopPrevDep()  { return false; }
        bool getPushPrevDep() { return false; }
        bool getPopNextDep()  { return getPopComp(); }
        bool getPushNextDep() { return getPushComp(); }

        llvm::Optional<uint16_t> getSramBase() { return uint16_t(0); }
        llvm::Optional<uint32_t> getDramBase() { return uint32_t(0); }
        llvm::Optional<uint16_t> getYSize()    { return uint16_t(0); }
        llvm::Optional<uint16_t> getXSize()    { return uint16_t(0); }
        llvm::Optional<uint16_t> getXStride()  { return uint16_t(0); }
        llvm::Optional<uint8_t>  getYPad0()    { return uint8_t(0); }
        llvm::Optional<uint8_t>  getYPad1()    { return uint8_t(0); }
        llvm::Optional<uint8_t>  getXPad0()    { return uint8_t(0); }
        llvm::Optional<uint8_t>  getXPad1()    { return uint8_t(0); }
    }];

    let results = (outs);
    let assemblyFormat = "attr-dict";
    let hasVerifier = 1;
}


//======================================================================================================================
// STORE OPERATIONS
//======================================================================================================================

// STORE MOV:  ACC rows -> DRAM, truncated to int8.
// vta.store.mov sram(<x|%>) dram(<x|%>) [y(<n>)] x(<x|%> [, <n>]) {pop_comp, push_comp}
// y and the stride are literal only (no SSA), absent = 1.
// Memory type (4 = OUT) and pads (0) are fixed.
def StoreMovOp : VTA_Store_Op<"store.mov", [AttrSizedOperandSegments]> {
    let arguments = (ins
        UnitAttr:$pop_comp,
        UnitAttr:$push_comp,

        Optional<I16>:$SramBaseOperand,
        OptionalAttr<I16Attr>:$SramBase,
        Optional<I32>:$DramBaseOperand,
        OptionalAttr<I32Attr>:$DramBase,
        OptionalAttr<I16Attr>:$StoreYSize,
        Optional<I16>:$XSizeOperand,
        OptionalAttr<I16Attr>:$XSize,
        OptionalAttr<I16Attr>:$StoreXStride
    );

    let extraClassDeclaration = [{
        uint8_t getOpcode() { return VTA_OPCODE_STORE; }
        uint8_t getMemoryType() { return 4; }

        bool getPopPrevDep()  { return getPopComp(); }
        bool getPushPrevDep() { return getPushComp(); }
        bool getPopNextDep()  { return false; }
        bool getPushNextDep() { return false; }

        // Literal-only fields with default 1.
        llvm::Optional<uint16_t> getYSize()   { return uint16_t(getStoreYSize().value_or(1)); }
        llvm::Optional<uint16_t> getXStride() { return uint16_t(getStoreXStride().value_or(1)); }

        llvm::Optional<uint8_t> getYPad0() { return uint8_t(0); }
        llvm::Optional<uint8_t> getYPad1() { return uint8_t(0); }
        llvm::Optional<uint8_t> getXPad0() { return uint8_t(0); }
        llvm::Optional<uint8_t> getXPad1() { return uint8_t(0); }
    }];

    let results = (outs);

    let assemblyFormat = [{
        `sram` `(` ($SramBase^):($SramBaseOperand)? `)`
        `dram` `(` ($DramBase^):($DramBaseOperand)? `)`
        (`y` `(` $StoreYSize^ `)`)?
        `x` `(` ($XSize^):($XSizeOperand)? (`,` $StoreXStride^)? `)`
        attr-dict
    }];

    let hasVerifier = 1;
}

// STORE NO-OP:  only passes a token on the store module.
// vta.store.nop {pop_comp, push_comp}
// Every field is fixed. Memory type 4 (OUT).
def StoreNopOp : VTA_Store_Op<"store.nop"> {
    let arguments = (ins
        UnitAttr:$pop_comp,
        UnitAttr:$push_comp
    );

    let extraClassDeclaration = [{
        uint8_t getOpcode() { return VTA_OPCODE_STORE; }
        uint8_t getMemoryType() { return 4; }

        bool getPopPrevDep()  { return getPopComp(); }
        bool getPushPrevDep() { return getPushComp(); }
        bool getPopNextDep()  { return false; }
        bool getPushNextDep() { return false; }

        llvm::Optional<uint16_t> getSramBase() { return uint16_t(0); }
        llvm::Optional<uint32_t> getDramBase() { return uint32_t(0); }
        llvm::Optional<uint16_t> getYSize()    { return uint16_t(0); }
        llvm::Optional<uint16_t> getXSize()    { return uint16_t(0); }
        llvm::Optional<uint16_t> getXStride()  { return uint16_t(0); }
        llvm::Optional<uint8_t>  getYPad0()    { return uint8_t(0); }
        llvm::Optional<uint8_t>  getYPad1()    { return uint8_t(0); }
        llvm::Optional<uint8_t>  getXPad0()    { return uint8_t(0); }
        llvm::Optional<uint8_t>  getXPad1()    { return uint8_t(0); }
    }];

    let results = (outs);
    let assemblyFormat = "attr-dict";
    let hasVerifier = 1;
}


//======================================================================================================================
// ALU OPERATIONS
//======================================================================================================================

// vta.comp.<min|max|add|shf|mul> uop(<x|%>, <x|%>) iter(<x|%>, <x|%>) dst(<x|%>, <x|%>) src(<x|%>, <x|%>) [imm(%v)] {pop_load, push_load, pop_store, push_store}
// imm is SSA only (arith.constant), no literal. Present = immediate mode, absent = register mode.
// ResetReg is fixed to false (reset is vta.comp.rst).
// Flags: pop_load/push_load = Pop/PushPrevDep, pop_store/push_store = Pop/PushNextDep.
class VTA_CompAluBase<string mnemonic, string aluOpcode> : VTA_Alu_Op<mnemonic, [AttrSizedOperandSegments]> {
    let arguments = (ins
        UnitAttr:$pop_load,
        UnitAttr:$push_load,
        UnitAttr:$pop_store,
        UnitAttr:$push_store,

        Optional<I8>:$UopBgnOperand,
        OptionalAttr<I8Attr>:$UopBgn,
        Optional<I8>:$UopEndOperand,
        OptionalAttr<I8Attr>:$UopEnd,
        Optional<I16>:$IterOutOperand,
        OptionalAttr<I16Attr>:$IterOut,
        Optional<I16>:$IterInOperand,
        OptionalAttr<I16Attr>:$IterIn,
        Optional<I8>:$DstFactorOutOperand,
        OptionalAttr<I8Attr>:$DstFactorOut,
        Optional<I8>:$DstFactorInOperand,
        OptionalAttr<I8Attr>:$DstFactorIn,
        Optional<I8>:$SrcFactorOutOperand,
        OptionalAttr<I8Attr>:$SrcFactorOut,
        Optional<I8>:$SrcFactorInOperand,
        OptionalAttr<I8Attr>:$SrcFactorIn,
        Optional<I16>:$ImmOperand
    );

    let extraClassDeclaration = [{
        uint8_t getOpcode() { return VTA_OPCODE_ALU; }
        bool getResetReg() { return false; }

        // Immediate mode = imm operand present. The literal Imm is fixed to 0 (unused).
        bool getUseImm() { return static_cast<bool>(getImmOperand()); }
        llvm::Optional<uint16_t> getImm() { return uint16_t(0); }

        bool getPopPrevDep()  { return getPopLoad(); }
        bool getPushPrevDep() { return getPushLoad(); }
        bool getPopNextDep()  { return getPopStore(); }
        bool getPushNextDep() { return getPushStore(); }
    }] # "\n        uint8_t getAluOpcode() { return " # aluOpcode # "; }\n";

    let results = (outs);

    let assemblyFormat = [{
        `uop` `(` ($UopBgn^):($UopBgnOperand)? `,` ($UopEnd^):($UopEndOperand)? `)`
        `iter` `(` ($IterOut^):($IterOutOperand)? `,` ($IterIn^):($IterInOperand)? `)`
        `dst` `(` ($DstFactorOut^):($DstFactorOutOperand)? `,` ($DstFactorIn^):($DstFactorInOperand)? `)`
        `src` `(` ($SrcFactorOut^):($SrcFactorOutOperand)? `,` ($SrcFactorIn^):($SrcFactorInOperand)? `)`
        (`imm` `(` $ImmOperand^ `)`)?
        attr-dict
    }];

    let hasVerifier = 1;
}

// ALU: MIN
def CompMinOp : VTA_CompAluBase<"comp.min", "0">;

// ALU: MAX
def CompMaxOp : VTA_CompAluBase<"comp.max", "1">;

// ALU: ADD
def CompAddOp : VTA_CompAluBase<"comp.add", "2">;

// ALU: SHIFT (both directions: positive = right, negative = left)
def CompShfOp : VTA_CompAluBase<"comp.shf", "3">;

// ALU: MUL
def CompMulOp : VTA_CompAluBase<"comp.mul", "4">;


//======================================================================================================================
// GEMM OPERATIONS
//======================================================================================================================

// GEMM ACCUMULATE:  acc += inp . wgt
// vta.comp.gemm uop(<x|%>, <x|%>) iter(<x|%>, <x|%>) acc(<x|%>, <x|%>) inp(<x|%>, <x|%>) wgt(<x|%>, <x|%>) {pop_load, push_load, pop_store, push_store}
// acc/inp/wgt = dst/src/wgt factors. ResetReg is fixed to false.
def CompGemmOp : VTA_Gemm_Op<"comp.gemm", [AttrSizedOperandSegments]> {
    let arguments = (ins
        UnitAttr:$pop_load,
        UnitAttr:$push_load,
        UnitAttr:$pop_store,
        UnitAttr:$push_store,

        Optional<I8>:$UopBgnOperand,
        OptionalAttr<I8Attr>:$UopBgn,
        Optional<I8>:$UopEndOperand,
        OptionalAttr<I8Attr>:$UopEnd,
        Optional<I16>:$IterOutOperand,
        OptionalAttr<I16Attr>:$IterOut,
        Optional<I16>:$IterInOperand,
        OptionalAttr<I16Attr>:$IterIn,
        Optional<I8>:$DstFactorOutOperand,
        OptionalAttr<I8Attr>:$DstFactorOut,
        Optional<I8>:$DstFactorInOperand,
        OptionalAttr<I8Attr>:$DstFactorIn,
        Optional<I8>:$SrcFactorOutOperand,
        OptionalAttr<I8Attr>:$SrcFactorOut,
        Optional<I8>:$SrcFactorInOperand,
        OptionalAttr<I8Attr>:$SrcFactorIn,
        Optional<I8>:$WgtFactorOutOperand,
        OptionalAttr<I8Attr>:$WgtFactorOut,
        Optional<I8>:$WgtFactorInOperand,
        OptionalAttr<I8Attr>:$WgtFactorIn
    );

    let extraClassDeclaration = [{
        uint8_t getOpcode() { return VTA_OPCODE_GEMM; }
        bool getResetReg() { return false; }

        bool getPopPrevDep()  { return getPopLoad(); }
        bool getPushPrevDep() { return getPushLoad(); }
        bool getPopNextDep()  { return getPopStore(); }
        bool getPushNextDep() { return getPushStore(); }
    }];

    let results = (outs);

    let assemblyFormat = [{
        `uop` `(` ($UopBgn^):($UopBgnOperand)? `,` ($UopEnd^):($UopEndOperand)? `)`
        `iter` `(` ($IterOut^):($IterOutOperand)? `,` ($IterIn^):($IterInOperand)? `)`
        `acc` `(` ($DstFactorOut^):($DstFactorOutOperand)? `,` ($DstFactorIn^):($DstFactorInOperand)? `)`
        `inp` `(` ($SrcFactorOut^):($SrcFactorOutOperand)? `,` ($SrcFactorIn^):($SrcFactorInOperand)? `)`
        `wgt` `(` ($WgtFactorOut^):($WgtFactorOutOperand)? `,` ($WgtFactorIn^):($WgtFactorInOperand)? `)`
        attr-dict
    }];

    let hasVerifier = 1;
}

// GEMM RESET:  zeroes the ACC rows the uops point at.
// vta.comp.rst uop(<x|%>, <x|%>) iter(<x|%>, <x|%>) [acc(<n>, <n>)] {pop_load, push_load, pop_store, push_store}
// acc steps are literal only (no SSA), absent = 0, 0. Src/wgt factors are fixed to 0, ResetReg to true.
def CompRstOp : VTA_Gemm_Op<"comp.rst", [AttrSizedOperandSegments]> {
    let arguments = (ins
        UnitAttr:$pop_load,
        UnitAttr:$push_load,
        UnitAttr:$pop_store,
        UnitAttr:$push_store,

        Optional<I8>:$UopBgnOperand,
        OptionalAttr<I8Attr>:$UopBgn,
        Optional<I8>:$UopEndOperand,
        OptionalAttr<I8Attr>:$UopEnd,
        Optional<I16>:$IterOutOperand,
        OptionalAttr<I16Attr>:$IterOut,
        Optional<I16>:$IterInOperand,
        OptionalAttr<I16Attr>:$IterIn,
        OptionalAttr<I8Attr>:$DstFactorOut,
        OptionalAttr<I8Attr>:$DstFactorIn
    );

    let extraClassDeclaration = [{
        uint8_t getOpcode() { return VTA_OPCODE_GEMM; }
        bool getResetReg() { return true; }

        bool getPopPrevDep()  { return getPopLoad(); }
        bool getPushPrevDep() { return getPushLoad(); }
        bool getPopNextDep()  { return getPopStore(); }
        bool getPushNextDep() { return getPushStore(); }

        llvm::Optional<uint8_t> getSrcFactorOut() { return uint8_t(0); }
        llvm::Optional<uint8_t> getSrcFactorIn()  { return uint8_t(0); }
        llvm::Optional<uint8_t> getWgtFactorOut() { return uint8_t(0); }
        llvm::Optional<uint8_t> getWgtFactorIn()  { return uint8_t(0); }
    }];

    let results = (outs);

    let assemblyFormat = [{
        `uop` `(` ($UopBgn^):($UopBgnOperand)? `,` ($UopEnd^):($UopEndOperand)? `)`
        `iter` `(` ($IterOut^):($IterOutOperand)? `,` ($IterIn^):($IterInOperand)? `)`
        (`acc` `(` $DstFactorOut^ `,` $DstFactorIn `)`)?
        attr-dict
    }];

    let hasVerifier = 1;
}

// COMPUTE NO-OP:  only passes a token on the compute module.
// vta.comp.nop {pop_load, push_load, pop_store, push_store}
// Encoded as a GEMM with an empty uop range. Every field is fixed.
def CompNopOp : VTA_Gemm_Op<"comp.nop"> {
    let arguments = (ins
        UnitAttr:$pop_load,
        UnitAttr:$push_load,
        UnitAttr:$pop_store,
        UnitAttr:$push_store
    );

    let extraClassDeclaration = [{
        uint8_t getOpcode() { return VTA_OPCODE_GEMM; }
        bool getResetReg() { return false; }

        bool getPopPrevDep()  { return getPopLoad(); }
        bool getPushPrevDep() { return getPushLoad(); }
        bool getPopNextDep()  { return getPopStore(); }
        bool getPushNextDep() { return getPushStore(); }

        llvm::Optional<uint8_t>  getUopBgn()       { return uint8_t(0); }
        llvm::Optional<uint8_t>  getUopEnd()       { return uint8_t(0); }
        llvm::Optional<uint16_t> getIterOut()      { return uint16_t(1); }
        llvm::Optional<uint16_t> getIterIn()       { return uint16_t(1); }
        llvm::Optional<uint8_t>  getDstFactorOut() { return uint8_t(0); }
        llvm::Optional<uint8_t>  getDstFactorIn()  { return uint8_t(0); }
        llvm::Optional<uint8_t>  getSrcFactorOut() { return uint8_t(0); }
        llvm::Optional<uint8_t>  getSrcFactorIn()  { return uint8_t(0); }
        llvm::Optional<uint8_t>  getWgtFactorOut() { return uint8_t(0); }
        llvm::Optional<uint8_t>  getWgtFactorIn()  { return uint8_t(0); }
    }];

    let results = (outs);
    let assemblyFormat = "attr-dict";
    let hasVerifier = 1;
}




//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//                                PASS DECLERATIONS
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////


//Passes.cpp via MLIRVTAPassIncGen in include/VTA/CMakeLists.txt.
//Factory called from vta-opt/vta-opt.cpp and vta-translate/vta-translate.cpp.

def CheckStructure : Pass<"vta-check-structure", "ModuleOp"> {}
def CheckUcode : Pass<"vta-check-ucode", "ModuleOp"> {}

def CheckDependancy : Pass<"vta-check-dependancy", "ModuleOp"> {}

def TransformUcodeToLoadOp : Pass<"vta-transform-ucode-to-loadop", "ModuleOp"> {}

def TransformGeneralStructure : Pass<"vta-transform-general-structure", "ModuleOp"> {}


















































































//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//                                OLD FULL OPS  (Hiding spot safe from Diego)
//          https://www.youtube.com/watch?v=coS2CdNd7Io&pp=ygUhaW5nbG9yaW91cyBiYXN0YXJkcyBvcGVuaW5nIHNjZW5l
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////

def LoadOp : VTA_Load_Op<"load_old", [AttrSizedOperandSegments]> {
    let arguments = (ins 
    DefaultValuedAttr<I1Attr, "false">:$PopPrevDep,
    DefaultValuedAttr<I1Attr, "false">:$PopNextDep,
    DefaultValuedAttr<I1Attr, "false">:$PushPrevDep,
    DefaultValuedAttr<I1Attr, "false">:$PushNextDep,
    //Selects the destination SRAM. 
    I8Attr:$MemoryType,
    //Offset within the destination SRAM
    Optional<I16>:$SramBaseOperand,
    OptionalAttr<I16Attr>:$SramBase,
    //Source byte address in DRAM
    Optional<I32>:$DramBaseOperand,
    OptionalAttr<I32Attr>:$DramBase,
    //Transfer shape: YSize rows of XSize elements, XStride bytes apart in DRAM.
    Optional<I16>:$YSizeOperand,
    OptionalAttr<I16Attr>:$YSize,
    Optional<I16>:$XSizeOperand,
    OptionalAttr<I16Attr>:$XSize,
    Optional<I16>:$XStrideOperand,
    OptionalAttr<I16Attr>:$XStride,
    //Padding around the transferred block
    Optional<I8>:$YPad0Operand,
    OptionalAttr<I8Attr>:$YPad0,
    Optional<I8>:$YPad1Operand,
    OptionalAttr<I8Attr>:$YPad1,
    Optional<I8>:$XPad0Operand,
    OptionalAttr<I8Attr>:$XPad0,
    Optional<I8>:$XPad1Operand,
    OptionalAttr<I8Attr>:$XPad1);

    let extraClassDeclaration = [{
        uint8_t getOpcode() { return VTA_OPCODE_LOAD; }
    }];

    let results = (outs);

    
    let builders = [
        OpBuilder<(ins
            "bool":$popPrevDep,
            "bool":$popNextDep,
            "bool":$pushPrevDep,
            "bool":$pushNextDep,
            "uint32_t":$memoryType,
            "uint32_t":$sramBase,
            "uint32_t":$dramBase,
            "uint32_t":$ySize,
            "uint32_t":$xSize,
            "uint32_t":$xStride,
            "uint32_t":$yPad0,
            "uint32_t":$yPad1,
            "uint32_t":$xPad0,
            "uint32_t":$xPad1
        )>
    ];
    
     //MemoryType in VTAOps.cpp
    let assemblyFormat = [{
        `mem` $MemoryType `,` 
        `sram` ($SramBase^):($SramBaseOperand)? `,`
        `dram` ($DramBase^):($DramBaseOperand)? `,`
        `size` ($YSize^):($YSizeOperand)? `x` ($XSize^):($XSizeOperand)? `,`
        `stride` ($XStride^):($XStrideOperand)? `,`
        `pad` ($YPad0^):($YPad0Operand)? `,` ($YPad1^):($YPad1Operand)? `,`
              ($XPad0^):($XPad0Operand)? `,` ($XPad1^):($XPad1Operand)?
        attr-dict
    }];
    let hasVerifier = 1;

}

def StoreOp : VTA_Store_Op<"store_old", [AttrSizedOperandSegments]> {
    let arguments = (ins
    DefaultValuedAttr<I1Attr, "false">:$PopPrevDep,
    DefaultValuedAttr<I1Attr, "false">:$PopNextDep,
    DefaultValuedAttr<I1Attr, "false">:$PushPrevDep,
    DefaultValuedAttr<I1Attr, "false">:$PushNextDep,
    //Selects the destination SRAM. 
    I8Attr:$MemoryType,
    //Offset within the destination SRAM
    Optional<I16>:$SramBaseOperand,
    OptionalAttr<I16Attr>:$SramBase,
    //Source byte address in DRAM
    Optional<I32>:$DramBaseOperand,
    OptionalAttr<I32Attr>:$DramBase,
    //Transfer shape: YSize rows of XSize elements, XStride bytes apart in DRAM.
    Optional<I16>:$YSizeOperand,
    OptionalAttr<I16Attr>:$YSize,
    Optional<I16>:$XSizeOperand,
    OptionalAttr<I16Attr>:$XSize,
    Optional<I16>:$XStrideOperand,
    OptionalAttr<I16Attr>:$XStride,
    //Padding around the transferred block
    Optional<I8>:$YPad0Operand,
    OptionalAttr<I8Attr>:$YPad0,
    Optional<I8>:$YPad1Operand,
    OptionalAttr<I8Attr>:$YPad1,
    Optional<I8>:$XPad0Operand,
    OptionalAttr<I8Attr>:$XPad0,
    Optional<I8>:$XPad1Operand,
    OptionalAttr<I8Attr>:$XPad1);

    let extraClassDeclaration = [{
        uint8_t getOpcode() { return VTA_OPCODE_STORE; }
    }];

    let results = (outs);
    
    let builders = [
        OpBuilder<(ins
            "bool":$popPrevDep,
            "bool":$popNextDep,
            "bool":$pushPrevDep,
            "bool":$pushNextDep,
            "uint32_t":$memoryType,
            "uint32_t":$sramBase,
            "uint32_t":$dramBase,
            "uint32_t":$ySize,
            "uint32_t":$xSize,
            "uint32_t":$xStride,
            "uint32_t":$yPad0,
            "uint32_t":$yPad1,
            "uint32_t":$xPad0,
            "uint32_t":$xPad1
        )>
    ];
    
     //MemoryType in VTAOps.cpp
    let assemblyFormat = [{
        `mem` $MemoryType `,`
        `sram` ($SramBase^):($SramBaseOperand)? `,`
        `dram` ($DramBase^):($DramBaseOperand)? `,`
        `size` ($YSize^):($YSizeOperand)? `x` ($XSize^):($XSizeOperand)? `,`
        `stride` ($XStride^):($XStrideOperand)? `,`
        `pad` ($YPad0^):($YPad0Operand)? `,` ($YPad1^):($YPad1Operand)? `,`
              ($XPad0^):($XPad0Operand)? `,` ($XPad1^):($XPad1Operand)?
        attr-dict
    }];
    let hasVerifier = 1;
}

def GemmOp : VTA_Gemm_Op<"gemm_old", [AttrSizedOperandSegments]> {
    let arguments = (ins
    DefaultValuedAttr<I1Attr, "false">:$PopPrevDep,
    DefaultValuedAttr<I1Attr, "false">:$PopNextDep,
    DefaultValuedAttr<I1Attr, "false">:$PushPrevDep,
    DefaultValuedAttr<I1Attr, "false">:$PushNextDep,
    I1Attr:$ResetReg,
    //Range of uop records to execute
    Optional<I8>:$UopBgnOperand,
    OptionalAttr<I8Attr>:$UopBgn,
    Optional<I8>:$UopEndOperand,
    OptionalAttr<I8Attr>:$UopEnd,
    //Loop shape: IterOut iterations of IterIn.
    Optional<I16>:$IterOutOperand,
    OptionalAttr<I16Attr>:$IterOut,
    Optional<I16>:$IterInOperand,
    OptionalAttr<I16Attr>:$IterIn,
    //Address multipliers applied when advancing the acc/src/wgt pointers.
    Optional<I8>:$DstFactorOutOperand,
    OptionalAttr<I8Attr>:$DstFactorOut,
    Optional<I8>:$DstFactorInOperand,
    OptionalAttr<I8Attr>:$DstFactorIn,
    Optional<I8>:$SrcFactorOutOperand,
    OptionalAttr<I8Attr>:$SrcFactorOut,
    Optional<I8>:$SrcFactorInOperand,
    OptionalAttr<I8Attr>:$SrcFactorIn,
    Optional<I8>:$WgtFactorOutOperand,
    OptionalAttr<I8Attr>:$WgtFactorOut,
    Optional<I8>:$WgtFactorInOperand,
    OptionalAttr<I8Attr>:$WgtFactorIn);

    let extraClassDeclaration = [{
        uint8_t getOpcode() { return VTA_OPCODE_GEMM; }
    }];

    let results = (outs);

    let builders = [
        OpBuilder<(ins
            "bool":$popPrevDep,
            "bool":$popNextDep,
            "bool":$pushPrevDep,
            "bool":$pushNextDep,
            "bool":$resetReg,
            "uint32_t":$uopBgn,
            "uint32_t":$uopEnd,
            "uint32_t":$iterOut,
            "uint32_t":$iterIn,
            "uint32_t":$dstFactorOut,
            "uint32_t":$dstFactorIn,
            "uint32_t":$srcFactorOut,
            "uint32_t":$srcFactorIn,
            "uint32_t":$wgtFactorOut,
            "uint32_t":$wgtFactorIn
        )>
    ];

    let assemblyFormat = [{
        `reset` $ResetReg `,`
        `uop` ($UopBgn^):($UopBgnOperand)? `to` ($UopEnd^):($UopEndOperand)? `,`
        `iter` ($IterOut^):($IterOutOperand)? `x` ($IterIn^):($IterInOperand)? `,`
        `dst` ($DstFactorOut^):($DstFactorOutOperand)? `,` ($DstFactorIn^):($DstFactorInOperand)? `,`
        `src` ($SrcFactorOut^):($SrcFactorOutOperand)? `,` ($SrcFactorIn^):($SrcFactorInOperand)? `,`
        `wgt` ($WgtFactorOut^):($WgtFactorOutOperand)? `,` ($WgtFactorIn^):($WgtFactorInOperand)?
        attr-dict
    }];
    let hasVerifier = 1;
}

def AluOp : VTA_Alu_Op<"alu_old", [AttrSizedOperandSegments]> {
    let arguments = (ins
    DefaultValuedAttr<I1Attr, "false">:$PopPrevDep,
    DefaultValuedAttr<I1Attr, "false">:$PopNextDep,
    DefaultValuedAttr<I1Attr, "false">:$PushPrevDep,
    DefaultValuedAttr<I1Attr, "false">:$PushNextDep,
    I1Attr:$ResetReg,
    Optional<I8>:$UopBgnOperand,
    OptionalAttr<I8Attr>:$UopBgn,
    Optional<I8>:$UopEndOperand,
    OptionalAttr<I8Attr>:$UopEnd,
    Optional<I16>:$IterOutOperand,
    OptionalAttr<I16Attr>:$IterOut,
    Optional<I16>:$IterInOperand,
    OptionalAttr<I16Attr>:$IterIn,
    Optional<I8>:$DstFactorOutOperand,
    OptionalAttr<I8Attr>:$DstFactorOut,
    Optional<I8>:$DstFactorInOperand,
    OptionalAttr<I8Attr>:$DstFactorIn,
    Optional<I8>:$SrcFactorOutOperand,
    OptionalAttr<I8Attr>:$SrcFactorOut,
    Optional<I8>:$SrcFactorInOperand,
    OptionalAttr<I8Attr>:$SrcFactorIn,
    //Selects MIN/MAX/ADD/SHR/MUL
    I8Attr:$AluOpcode,
    //If true, the second operand is Imm instead of an SRAM read.
    I1Attr:$UseImm,
    Optional<I16>:$ImmOperand,
    OptionalAttr<I16Attr>:$Imm);

    let extraClassDeclaration = [{
        uint8_t getOpcode() { return VTA_OPCODE_ALU; }
    }];

    let results = (outs);

    let builders = [
        OpBuilder<(ins
            "bool":$popPrevDep,
            "bool":$popNextDep,
            "bool":$pushPrevDep,
            "bool":$pushNextDep,
            "bool":$resetReg,
            "uint32_t":$uopBgn,
            "uint32_t":$uopEnd,
            "uint32_t":$iterOut,
            "uint32_t":$iterIn,
            "uint32_t":$dstFactorOut,
            "uint32_t":$dstFactorIn,
            "uint32_t":$srcFactorOut,
            "uint32_t":$srcFactorIn,
            "uint32_t":$aluOpcode,
            "bool":$useImm,
            "uint32_t":$imm
        )>
    ];

    let assemblyFormat = [{
        `reset` $ResetReg `,`
        `uop` ($UopBgn^):($UopBgnOperand)? `to` ($UopEnd^):($UopEndOperand)? `,`
        `iter` ($IterOut^):($IterOutOperand)? `x` ($IterIn^):($IterInOperand)? `,`
        `dst` ($DstFactorOut^):($DstFactorOutOperand)? `,` ($DstFactorIn^):($DstFactorInOperand)? `,`
        `src` ($SrcFactorOut^):($SrcFactorOutOperand)? `,` ($SrcFactorIn^):($SrcFactorInOperand)? `,`
        `alu` $AluOpcode `,`
        `imm` $UseImm `,` ($Imm^):($ImmOperand)?
        attr-dict
    }];
    let hasVerifier = 1;
}

#endif // VTA_OPS






