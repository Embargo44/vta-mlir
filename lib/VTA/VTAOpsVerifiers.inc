//Verifier implementations. Fills in verify() declared by VTAOps.td.

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//                                 SHARED VERIFICATION Methods
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
#include "mlir/Dialect/Arithmetic/IR/Arithmetic.h"



// Resolve an SSA constant operand; otherwise use the literal attribute value.
static int64_t getArithConstantValue(Value operand) {
    Operation *constantOp = operand.getDefiningOp();
    return constantOp->getAttrOfType<IntegerAttr>("value").getInt();
}

template <typename T>
static int64_t getFieldValue(Value operand, llvm::Optional<T> attributeValue) {
    return operand ? getArithConstantValue(operand)
                   : static_cast<int64_t>(attributeValue.value_or(0));
}


//Verifier so all the values are arith.constant
static LogicalResult verifyConstantOperands(Operation *op) {
    for (OpOperand &use : op->getOpOperands()) {
        auto cst = use.get().getDefiningOp<arith::ConstantOp>();  // null for block args / other ops
        if (!cst || !cst.getValue().isa<IntegerAttr>())
            return op->emitOpError("operand #")
                   << use.getOperandNumber()
                   << " must be defined by an integer arith.constant";
    }
    return success();
}






//////////////////////////////////////////////////////////////////////////////////////////////
//                                   Other Verification Methods
//////////////////////////////////////////////////////////////////////////////////////////////

// FuncOp
LogicalResult FuncOp::verify() {
    //Body must not be empty. At minimum a vta.finish terminator.
    Block &body = getBody().front();
    if (body.empty()) {
        return emitOpError("function body must not be empty");
    }

    //Every op in the body must be a VTA op (except the terminator, which
    //is vta.finish and is also a VTA op).
    // Every operation must belong to either the VTA or arith dialect.
    for (Operation &op : body) {
        Dialect *dialect = op.getDialect();

        if (dialect != getOperation()->getDialect() &&
            dialect->getNamespace() != "arith") {
            return op.emitOpError(
                "expected only VTA or arith ops inside vta.func");
        }
    }

    //Terminator must be vta.finish.
    Operation *terminator = body.getTerminator();
    if (!isa<vta::FinishOp>(terminator)) {
        return terminator->emitOpError("expected vta.finish as terminator");
    }

    return success();
}

// UcodeOp
LogicalResult UcodeOp::verify() {
    if (getRecords().empty())
        return emitOpError("Records must not be empty");

    if (getRecords().size() > (size_t)(1 << VTA_LOG_UOP_BUFF_DEPTH))
        return emitOpError("ucode has more records than the UOP buffer can hold");

    //Each record is [dst, src, wgt], indexing into acc, inp, wgt respectively.
    for (Attribute a : getRecords()) {
        auto triple = a.dyn_cast<ArrayAttr>();
        if (!triple || triple.size() != 3)
            return emitOpError("each record must be a triple (dst, src, wgt)");

        int64_t dst = triple[0].cast<IntegerAttr>().getInt();
        int64_t src = triple[1].cast<IntegerAttr>().getInt();
        int64_t wgt = triple[2].cast<IntegerAttr>().getInt();

        if (dst < 0 || dst >= (1LL << VTA_LOG_ACC_BUFF_DEPTH))
            return emitOpError("ucode dst index out of range");
        if (src < 0 || src >= (1LL << VTA_LOG_INP_BUFF_DEPTH))
            return emitOpError("ucode src index out of range");
        if (wgt < 0 || wgt >= (1LL << VTA_LOG_WGT_BUFF_DEPTH))
            return emitOpError("ucode wgt index out of range");
    }
    return success();
}






//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//                                 LoadOP CUSTOM
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////

// vta.load.mov
// Errors: pads > 15, block does not fit the target buffer.
// Warnings: zero size, stride < x when y > 1 (rows overlap in DRAM).
LogicalResult LoadMovOp::verify() {
    //Verifier so all the values are arith.constant
    if (failed(verifyConstantOperands(getOperation()))) return failure();

    int64_t yPad0 = getYPad0().value_or(0);
    int64_t yPad1 = getYPad1().value_or(0);
    int64_t xPad0 = getXPad0().value_or(0);
    int64_t xPad1 = getXPad1().value_or(0);

    if (yPad0 > 15)
        return emitOpError("pad_top must be 0-15");
    if (yPad1 > 15)
        return emitOpError("pad_bot must be 0-15");
    if (xPad0 > 15)
        return emitOpError("pad_lft must be 0-15");
    if (xPad1 > 15)
        return emitOpError("pad_rgt must be 0-15");

    int64_t ySize   = getFieldValue(getYSizeOperand(), getYSize());
    int64_t xSize   = getFieldValue(getXSizeOperand(), getXSize());
    int64_t xStride = getFieldValue(getXStrideOperand(), getXStride());

    // Buffer bounds: SramBase + total elements must fit the SRAM depth.
    int64_t extent = (ySize + yPad0 + yPad1) * (xSize + xPad0 + xPad1);
    int64_t depth;
    switch (getMemoryType()) {
        case 0: depth = 1 << VTA_LOG_UOP_BUFF_DEPTH; break;   // uop
        case 1: depth = 1 << VTA_LOG_WGT_BUFF_DEPTH; break;   // wgt
        case 2: depth = 1 << VTA_LOG_INP_BUFF_DEPTH; break;   // inp
        case 3: depth = 1 << VTA_LOG_ACC_BUFF_DEPTH; break;   // acc32
        case 5: depth = 1 << VTA_LOG_ACC_BUFF_DEPTH; break;   // acc8 (also lands in ACC)
        default: return success();
    }
    if (getFieldValue(getSramBaseOperand(), getSramBase()) + extent > depth)
        return emitOpError("load exceeds SRAM buffer bounds");

    // Warnings only.
    if (ySize == 0 || xSize == 0)
        ::mlir::emitWarning(getLoc(), "load has zero size (y or x is 0); it transfers nothing");
    if (ySize > 1 && xStride < xSize)
        ::mlir::emitWarning(getLoc(), "stride is smaller than x; rows overlap in DRAM");

    return success();
}

// All fields fixed: nothing to check.
LogicalResult LoadNopOp::verify() {
    return success();
}

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//                                 StoreOP CUSTOM
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////

// vta.store.mov
// Errors: block does not fit the buffer. (Memory type and pads are fixed by the op, not checked.)
// Warnings: zero size, stride < x when y > 1 (rows overlap in DRAM).
LogicalResult StoreMovOp::verify() {
    //Verifier so all the values are arith.constant
    if (failed(verifyConstantOperands(getOperation()))) return failure();

    int64_t ySize   = getYSize().value_or(1);      // literal only, default 1
    int64_t xSize   = getFieldValue(getXSizeOperand(), getXSize());
    int64_t xStride = getXStride().value_or(1);    // literal only, default 1

    // Buffer bounds on the OUT buffer.
    int64_t extent = ySize * xSize;
    int64_t depth = 1 << VTA_LOG_OUT_BUFF_DEPTH;
    if (getFieldValue(getSramBaseOperand(), getSramBase()) + extent > depth)
        return emitOpError("store exceeds SRAM buffer bounds");

    // Warnings only.
    if (ySize == 0 || xSize == 0)
        ::mlir::emitWarning(getLoc(), "store has zero size (y or x is 0); it transfers nothing");
    if (ySize > 1 && xStride < xSize)
        ::mlir::emitWarning(getLoc(), "stride is smaller than x; rows overlap in DRAM");

    return success();
}

// All fields fixed: nothing to check.
LogicalResult StoreNopOp::verify() {
    return success();
}


//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//                                ALU OP CUSTOM
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////

// vta.comp.min
// ResetReg is fixed to false on ALU ops, so the uop range must never be empty.
LogicalResult CompMinOp::verify() {
    //Verifier so all the values are arith.constant
    if (failed(verifyConstantOperands(getOperation()))) return failure();

    int64_t uopBgn  = getFieldValue(getUopBgnOperand(), getUopBgn());
    int64_t uopEnd  = getFieldValue(getUopEndOperand(), getUopEnd());
    int64_t iterOut = getFieldValue(getIterOutOperand(), getIterOut());
    int64_t iterIn  = getFieldValue(getIterInOperand(), getIterIn());

    if (uopBgn > 127)
        return emitOpError("uop begin must be 0-127");
    if (uopEnd <= uopBgn)
        return emitOpError("uop range must not be empty (end must be > begin)");
    if (iterOut < 1 || iterOut > 16383)
        return emitOpError("iter out must be 1-16383");
    if (iterIn < 1 || iterIn > 16383)
        return emitOpError("iter in must be 1-16383");
    if (getFieldValue(getDstFactorOutOperand(), getDstFactorOut()) > 127)
        return emitOpError("dst factor out must be 0-127");
    if (getFieldValue(getDstFactorInOperand(), getDstFactorIn()) > 127)
        return emitOpError("dst factor in must be 0-127");
    if (getFieldValue(getSrcFactorOutOperand(), getSrcFactorOut()) > 127)
        return emitOpError("src factor out must be 0-127");
    if (getFieldValue(getSrcFactorInOperand(), getSrcFactorIn()) > 127)
        return emitOpError("src factor in must be 0-127");

    return success();
}

// vta.comp.max
// ResetReg is fixed to false on ALU ops, so the uop range must never be empty.
LogicalResult CompMaxOp::verify() {
    //Verifier so all the values are arith.constant
    if (failed(verifyConstantOperands(getOperation()))) return failure();

    int64_t uopBgn  = getFieldValue(getUopBgnOperand(), getUopBgn());
    int64_t uopEnd  = getFieldValue(getUopEndOperand(), getUopEnd());
    int64_t iterOut = getFieldValue(getIterOutOperand(), getIterOut());
    int64_t iterIn  = getFieldValue(getIterInOperand(), getIterIn());

    if (uopBgn > 127)
        return emitOpError("uop begin must be 0-127");
    if (uopEnd <= uopBgn)
        return emitOpError("uop range must not be empty (end must be > begin)");
    if (iterOut < 1 || iterOut > 16383)
        return emitOpError("iter out must be 1-16383");
    if (iterIn < 1 || iterIn > 16383)
        return emitOpError("iter in must be 1-16383");
    if (getFieldValue(getDstFactorOutOperand(), getDstFactorOut()) > 127)
        return emitOpError("dst factor out must be 0-127");
    if (getFieldValue(getDstFactorInOperand(), getDstFactorIn()) > 127)
        return emitOpError("dst factor in must be 0-127");
    if (getFieldValue(getSrcFactorOutOperand(), getSrcFactorOut()) > 127)
        return emitOpError("src factor out must be 0-127");
    if (getFieldValue(getSrcFactorInOperand(), getSrcFactorIn()) > 127)
        return emitOpError("src factor in must be 0-127");

    return success();
}

// vta.comp.add
// ResetReg is fixed to false on ALU ops, so the uop range must never be empty.
LogicalResult CompAddOp::verify() {
    //Verifier so all the values are arith.constant
    if (failed(verifyConstantOperands(getOperation()))) return failure();

    int64_t uopBgn  = getFieldValue(getUopBgnOperand(), getUopBgn());
    int64_t uopEnd  = getFieldValue(getUopEndOperand(), getUopEnd());
    int64_t iterOut = getFieldValue(getIterOutOperand(), getIterOut());
    int64_t iterIn  = getFieldValue(getIterInOperand(), getIterIn());

    if (uopBgn > 127)
        return emitOpError("uop begin must be 0-127");
    if (uopEnd <= uopBgn)
        return emitOpError("uop range must not be empty (end must be > begin)");
    if (iterOut < 1 || iterOut > 16383)
        return emitOpError("iter out must be 1-16383");
    if (iterIn < 1 || iterIn > 16383)
        return emitOpError("iter in must be 1-16383");
    if (getFieldValue(getDstFactorOutOperand(), getDstFactorOut()) > 127)
        return emitOpError("dst factor out must be 0-127");
    if (getFieldValue(getDstFactorInOperand(), getDstFactorIn()) > 127)
        return emitOpError("dst factor in must be 0-127");
    if (getFieldValue(getSrcFactorOutOperand(), getSrcFactorOut()) > 127)
        return emitOpError("src factor out must be 0-127");
    if (getFieldValue(getSrcFactorInOperand(), getSrcFactorIn()) > 127)
        return emitOpError("src factor in must be 0-127");

    return success();
}

// vta.comp.shf
// ResetReg is fixed to false on ALU ops, so the uop range must never be empty.
LogicalResult CompShfOp::verify() {
    //Verifier so all the values are arith.constant
    if (failed(verifyConstantOperands(getOperation()))) return failure();

    int64_t uopBgn  = getFieldValue(getUopBgnOperand(), getUopBgn());
    int64_t uopEnd  = getFieldValue(getUopEndOperand(), getUopEnd());
    int64_t iterOut = getFieldValue(getIterOutOperand(), getIterOut());
    int64_t iterIn  = getFieldValue(getIterInOperand(), getIterIn());

    if (uopBgn > 127)
        return emitOpError("uop begin must be 0-127");
    if (uopEnd <= uopBgn)
        return emitOpError("uop range must not be empty (end must be > begin)");
    if (iterOut < 1 || iterOut > 16383)
        return emitOpError("iter out must be 1-16383");
    if (iterIn < 1 || iterIn > 16383)
        return emitOpError("iter in must be 1-16383");
    if (getFieldValue(getDstFactorOutOperand(), getDstFactorOut()) > 127)
        return emitOpError("dst factor out must be 0-127");
    if (getFieldValue(getDstFactorInOperand(), getDstFactorIn()) > 127)
        return emitOpError("dst factor in must be 0-127");
    if (getFieldValue(getSrcFactorOutOperand(), getSrcFactorOut()) > 127)
        return emitOpError("src factor out must be 0-127");
    if (getFieldValue(getSrcFactorInOperand(), getSrcFactorIn()) > 127)
        return emitOpError("src factor in must be 0-127");

    return success();
}

// vta.comp.mul
// ResetReg is fixed to false on ALU ops, so the uop range must never be empty.
LogicalResult CompMulOp::verify() {
    //Verifier so all the values are arith.constant
    if (failed(verifyConstantOperands(getOperation()))) return failure();

    int64_t uopBgn  = getFieldValue(getUopBgnOperand(), getUopBgn());
    int64_t uopEnd  = getFieldValue(getUopEndOperand(), getUopEnd());
    int64_t iterOut = getFieldValue(getIterOutOperand(), getIterOut());
    int64_t iterIn  = getFieldValue(getIterInOperand(), getIterIn());

    if (uopBgn > 127)
        return emitOpError("uop begin must be 0-127");
    if (uopEnd <= uopBgn)
        return emitOpError("uop range must not be empty (end must be > begin)");
    if (iterOut < 1 || iterOut > 16383)
        return emitOpError("iter out must be 1-16383");
    if (iterIn < 1 || iterIn > 16383)
        return emitOpError("iter in must be 1-16383");
    if (getFieldValue(getDstFactorOutOperand(), getDstFactorOut()) > 127)
        return emitOpError("dst factor out must be 0-127");
    if (getFieldValue(getDstFactorInOperand(), getDstFactorIn()) > 127)
        return emitOpError("dst factor in must be 0-127");
    if (getFieldValue(getSrcFactorOutOperand(), getSrcFactorOut()) > 127)
        return emitOpError("src factor out must be 0-127");
    if (getFieldValue(getSrcFactorInOperand(), getSrcFactorIn()) > 127)
        return emitOpError("src factor in must be 0-127");

    //    if (alu.getUseImm() && alu.getAluOpcode() == 4) {
    //    if (alu.getImm() >= (1 << VTA_MUL_ARG_BIT_WIDTH))
    //        return op->emitOpError("MUL immediate must fit in 8 bits");}

    return success();
}



//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//                                 GemmOP CUSTOM
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////

// vta.comp.gemm
// ResetReg is fixed to false, so the uop range must not be empty.
LogicalResult CompGemmOp::verify() {
    //Verifier so all the values are arith.constant
    if (failed(verifyConstantOperands(getOperation()))) return failure();

    int64_t uopBgn  = getFieldValue(getUopBgnOperand(), getUopBgn());
    int64_t uopEnd  = getFieldValue(getUopEndOperand(), getUopEnd());
    int64_t iterOut = getFieldValue(getIterOutOperand(), getIterOut());
    int64_t iterIn  = getFieldValue(getIterInOperand(), getIterIn());

    if (uopBgn > 127)
        return emitOpError("uop begin must be 0-127");
    if (uopEnd <= uopBgn)
        return emitOpError("uop range must not be empty (end must be > begin)");
    if (iterOut < 1 || iterOut > 16383)
        return emitOpError("iter out must be 1-16383");
    if (iterIn < 1 || iterIn > 16383)
        return emitOpError("iter in must be 1-16383");
    if (getFieldValue(getDstFactorOutOperand(), getDstFactorOut()) > 127)
        return emitOpError("acc factor out must be 0-127");
    if (getFieldValue(getDstFactorInOperand(), getDstFactorIn()) > 127)
        return emitOpError("acc factor in must be 0-127");
    if (getFieldValue(getSrcFactorOutOperand(), getSrcFactorOut()) > 127)
        return emitOpError("inp factor out must be 0-127");
    if (getFieldValue(getSrcFactorInOperand(), getSrcFactorIn()) > 127)
        return emitOpError("inp factor in must be 0-127");
    if (getFieldValue(getWgtFactorOutOperand(), getWgtFactorOut()) > 127)
        return emitOpError("wgt factor out must be 0-127");
    if (getFieldValue(getWgtFactorInOperand(), getWgtFactorIn()) > 127)
        return emitOpError("wgt factor in must be 0-127");

    return success();
}

// vta.comp.rst
// ResetReg is fixed to true: an empty uop range is allowed. acc steps are literal only.
LogicalResult CompRstOp::verify() {
    //Verifier so all the values are arith.constant
    if (failed(verifyConstantOperands(getOperation()))) return failure();

    int64_t uopBgn  = getFieldValue(getUopBgnOperand(), getUopBgn());
    int64_t uopEnd  = getFieldValue(getUopEndOperand(), getUopEnd());
    int64_t iterOut = getFieldValue(getIterOutOperand(), getIterOut());
    int64_t iterIn  = getFieldValue(getIterInOperand(), getIterIn());

    if (uopBgn > 127)
        return emitOpError("uop begin must be 0-127");
    if (uopBgn > uopEnd)
        return emitOpError("uop begin must be <= uop end");
    if (iterOut < 1 || iterOut > 16383)
        return emitOpError("iter out must be 1-16383");
    if (iterIn < 1 || iterIn > 16383)
        return emitOpError("iter in must be 1-16383");
    if (getDstFactorOut().value_or(0) > 127)
        return emitOpError("acc factor out must be 0-127");
    if (getDstFactorIn().value_or(0) > 127)
        return emitOpError("acc factor in must be 0-127");

    return success();
}

// Empty uop range (0 to 0) with reset false is intentional here: not checked.
LogicalResult CompNopOp::verify() {
    return success();
}










//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//                                 Old OP VERIFIERS
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////

LogicalResult LoadOp::verify() {
    return success();
}

LogicalResult StoreOp::verify() {
    return success();
}

LogicalResult AluOp::verify() {
    //return verifyAlu(*this);
    return success();
}

LogicalResult GemmOp::verify() {
    return success();
}





/*

cd ~/vta-mlir/build
make check-vta

*/