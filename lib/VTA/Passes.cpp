//                                IMPLEMENTS PASSES. CALLED FROM VTA-OPT AND VTA-TRANSLATE
//======================================================================================================================//
// Order matters:
//   1. mlir/Pass/Pass.h brings OperationPass into scope.
//   2. `using namespace mlir` is required because the generated VTAPasses.h.inc refers to `ModuleOp` unqualified.
//   3. GEN_PASS_CLASSES must be defined before the .inc, because the .inc gates the base-class block on it.


//custom description file for hardware
#include "VTA/CustomHardwareDescription.h"

// Standard MLIR infrastructure.
#include "mlir/IR/BuiltinOps.h"
#include "mlir/Pass/Pass.h"
#include "mlir/Pass/PassManager.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"

// Generated from VTAOps.td
#include "VTA/VTADialect.h"
#include "VTA/VTAOps.h"

//for the ucode pass
#include <array>

using namespace mlir;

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

#define GEN_PASS_CLASSES
#include "VTA/VTAPasses.h.inc"

#include "VTA/Passes.h"  // factory declarations for the passes

namespace mlir { namespace vta { namespace {

//========================================================================================================================//
//                                        //PASS DECLARATIONS
//========================================================================================================================//

//Checks program shape: one vta.func, at least one load.
struct CheckStructurePass : public CheckStructureBase<CheckStructurePass> {
    void runOnOperation() override;
};

//Everything tied to the ucode op: first op is ucode, exactly one, UopEnd fits size.
struct CheckUcodePass : public CheckUcodeBase<CheckUcodePass> {
    void runOnOperation() override;
};

//Inserts a vta.load that copies the ucode records into uop SRAM.
struct TransformUcodeToLoadOpPass : public TransformUcodeToLoadOpBase<TransformUcodeToLoadOpPass> {
    void runOnOperation() override;
};

//Scans the token queues for balance, dead flags, and unreachable finish.
struct CheckDependancyPass : public CheckDependancyBase<CheckDependancyPass> {
    void runOnOperation() override;
};

//One vta.ucode per function, built here. Merges every local vta.ucode and shifts uop(i, j) of the ops below each one.
struct TransformCollectUcodePass : public TransformCollectUcodeBase<TransformCollectUcodePass> {
    void runOnOperation() override;
};

//Turns every vta.matmul.kernel into a local vta.ucode (one uop per column of C) + one flagless vta.comp.gemm.
struct TransformLowerMatmulKernelPass : public TransformLowerMatmulKernelBase<TransformLowerMatmulKernelPass> {
    void runOnOperation() override;
};

//Splits every vta.matmul into 16x16 blocks: loads, reset, one kernel, stores, with all flags.
struct TransformLowerMatmulPass : public TransformLowerMatmulBase<TransformLowerMatmulPass> {
    void runOnOperation() override;
};

//Lowers every vta.fc: loads, bias or reset, one kernel, shift/clamp/ReLU, stores, with all flags.
struct TransformLowerFcPass : public TransformLowerFcBase<TransformLowerFcPass> {
    void runOnOperation() override;
};


//========================================================================================================================//
//                                        //PASSES FUNCTIONALITY
//========================================================================================================================//

//Checks program shape: one vta.func, at least one load.
void CheckStructurePass::runOnOperation() {
    ModuleOp module = getOperation();

    // Exactly one vta.func.
    llvm::SmallVector<vta::FuncOp> funcs;
    module.walk([&](vta::FuncOp f) { funcs.push_back(f); });
    if (funcs.size() != 1) {
        module.emitError("expected exactly one vta.func, found ")
            << funcs.size();
        signalPassFailure();
        return;
    }

    // At least one vta.load.
    bool hasLoad = false;
    module.walk([&](vta::LoadOpInterface) { hasLoad = true; });
    if (!hasLoad) {
        module.emitError("module must contain at least one vta.load");
        return;
    }

    // Nested call to CheckUcode.
    PassManager inner(module.getContext());
    inner.addPass(createCheckUcodePass());
    if (failed(inner.run(module)))
        signalPassFailure();
}

//===============================================================================//
//Everything that has to do with the ucode op.
void CheckUcodePass::runOnOperation() {
    ModuleOp module = getOperation();

    //walk
    llvm::SmallVector<Operation*> opSnapshot; //Just a snapshot
    module.walk([&](Operation *op) {
        if (isa<vta::UcodeOp, vta::LoadOpInterface, vta::StoreOpInterface,
                vta::GemmOpInterface, vta::AluOpInterface, vta::FinishOp>(op))
            opSnapshot.push_back(op);
    });

    if (opSnapshot.empty()) {
        module.emitError("module contains no VTA ops");
        signalPassFailure();
        return;
    }

    // First VTA op must be ucode.
    if (!isa<vta::UcodeOp>(opSnapshot[0])) {
        opSnapshot[0]->emitOpError("first VTA op must be vta.ucode");
        signalPassFailure();
        return;
    }

    // Exactly one ucode.
    int ucodeCount = 0;
    vta::UcodeOp theUcode;
    for (Operation *op : opSnapshot) {
        if (auto u = dyn_cast<vta::UcodeOp>(op)) {
            ucodeCount++;
            theUcode = u;
        }
    }
    if (ucodeCount != 1) {
        module.emitError("expected exactly one vta.ucode, found ")
            << ucodeCount;
        signalPassFailure();
        return;
    }

    // Every gemm/alu's UopEnd fits the ucode size.
    unsigned n = theUcode.getRecords().size();
    for (Operation *op : opSnapshot) {
        if (auto g = dyn_cast<vta::GemmOpInterface>(op)) {
            if (getFieldValue(g.getUopEndOperand(), g.getUopEnd()) > n) {
                g.emitOpError("UopEnd exceeds ucode record count");
                signalPassFailure();
                return;
            }
        }
        if (auto a = dyn_cast<vta::AluOpInterface>(op)) {
            if (getFieldValue(a.getUopEndOperand(), a.getUopEnd()) > n) {
                a.emitOpError("UopEnd exceeds ucode record count");
                signalPassFailure();
                return;
            }
        }
    }
}

//===============================================================================//
// CHECK_DEPENDANCY_PASS
    // OpKind: what pipeline role an op plays. Flag: the four dependency bits.
    // Queue: the four token queues between stages.
    enum class OpKind { Load, Compute, Store, Finish, None };
    enum class Flag { WaitPrev, WaitNext, SignalPrev, SignalNext, None };
    enum class Queue { LoadToCompute, ComputeToLoad, ComputeToStore, StoreToCompute, None };

    // Map an op to its pipeline role
    static OpKind kindOf(Operation *op) {
        if (auto load = dyn_cast<vta::LoadOpInterface>(op)) {
            uint8_t mem_type = load.getMemoryType();
            // UOP (0) and ACC (3) route to the Compute core
            if (mem_type == 0 || mem_type == 3) return OpKind::Compute;
            // INP (2) and WGT (1) route to the Load core
            return OpKind::Load;
        }
        if (isa<vta::StoreOpInterface>(op)) return OpKind::Store;
        if (isa<vta::GemmOpInterface, vta::AluOpInterface>(op)) return OpKind::Compute;
        if (isa<vta::FinishOp>(op)) return OpKind::Finish;
        return OpKind::None;
    }

    // Load only talks to compute (next side), store only on prev. Compute touches all four.
    static bool isFlagLive(OpKind k, Flag f) {
        switch (k) {
        case OpKind::Load:
            return f == Flag::WaitNext || f == Flag::SignalNext;
        case OpKind::Compute:
            return true; // ACC loads and ALUs can use all four flags
        case OpKind::Store:
            return f == Flag::WaitPrev || f == Flag::SignalPrev;
        case OpKind::Finish:
        case OpKind::None:
            return false;
        }
        return false;
    }

    // Read a flag from an op, whatever its concrete type.
    static bool readFlag(Operation *op, Flag f) {
        if (auto o = dyn_cast<vta::LoadOpInterface>(op)) {
            switch (f) {
            case Flag::WaitPrev: return o.getPopPrevDep();
            case Flag::WaitNext: return o.getPopNextDep();
            case Flag::SignalPrev: return o.getPushPrevDep();
            case Flag::SignalNext: return o.getPushNextDep();
            default: return false;
            }
        }
        if (auto o = dyn_cast<vta::StoreOpInterface>(op)) {
            switch (f) {
            case Flag::WaitPrev: return o.getPopPrevDep();
            case Flag::WaitNext: return o.getPopNextDep();
            case Flag::SignalPrev: return o.getPushPrevDep();
            case Flag::SignalNext: return o.getPushNextDep();
            default: return false;
            }
        }
        if (auto o = dyn_cast<vta::GemmOpInterface>(op)) {
            switch (f) {
            case Flag::WaitPrev: return o.getPopPrevDep();
            case Flag::WaitNext: return o.getPopNextDep();
            case Flag::SignalPrev: return o.getPushPrevDep();
            case Flag::SignalNext: return o.getPushNextDep();
            default: return false;
            }
        }
        if (auto o = dyn_cast<vta::AluOpInterface>(op)) {
            switch (f) {
            case Flag::WaitPrev: return o.getPopPrevDep();
            case Flag::WaitNext: return o.getPopNextDep();
            case Flag::SignalPrev: return o.getPushPrevDep();
            case Flag::SignalNext: return o.getPushNextDep();
            default: return false;
            }
        }
        return false;
    }

    // Which queue a flag touches for an op kind. Dead flags return None.
    static Queue queueOf(OpKind k, Flag f) {
        if (!isFlagLive(k, f)) return Queue::None;

        if (k == OpKind::Load) {
            if (f == Flag::WaitNext) return Queue::ComputeToLoad;
            if (f == Flag::SignalNext) return Queue::LoadToCompute;
        }
        if (k == OpKind::Compute) {
            if (f == Flag::WaitPrev) return Queue::LoadToCompute;
            if (f == Flag::WaitNext) return Queue::StoreToCompute;
            if (f == Flag::SignalPrev) return Queue::ComputeToLoad;
            if (f == Flag::SignalNext) return Queue::ComputeToStore;
        }
        if (k == OpKind::Store) {
            if (f == Flag::WaitPrev) return Queue::ComputeToStore;
            if (f == Flag::SignalPrev) return Queue::StoreToCompute;
        }
        return Queue::None;
    }

    //===============================================================================//
    void CheckDependancyPass::runOnOperation() {
        ModuleOp module = getOperation();

        //walk
        llvm::SmallVector<Operation*> opSnapshot;//// Snapshot of VTA ops in program order.
        module.walk([&](Operation *op) {
            if (isa<vta::UcodeOp, vta::LoadOpInterface, vta::StoreOpInterface,
                    vta::GemmOpInterface, vta::AluOpInterface, vta::FinishOp>(op))
                opSnapshot.push_back(op);
        });

        const Flag flags[] = { Flag::WaitPrev, Flag::WaitNext,
                            Flag::SignalPrev, Flag::SignalNext };

        // Check 1: warn on any flag that has no effect for its op kind.
        for (Operation *op : opSnapshot) {
            OpKind k = kindOf(op);
            if (k == OpKind::None || k == OpKind::Finish) continue;
            for (int i = 0; i < 4; i++) {
                if (readFlag(op, flags[i]) && !isFlagLive(k, flags[i]))
                    op->emitWarning("this flag has no effect for this op kind");
            }
        }

        // One counter per queue. Signals increment, waits decrement.
        int loadToCompute = 0;
        int computeToLoad = 0;
        int computeToStore = 0;
        int storeToCompute = 0;

        bool anyFlagSet = false;
        Operation *firstStuckOp = nullptr;
        Operation *finishOp = nullptr;

        // Decrement. False if the counter would go negative, i.e. a wait has no matching signal earlier in program order.
        auto dec = [&](Queue q, Operation *op) -> bool {
            switch (q) {
            case Queue::LoadToCompute:
                if (loadToCompute == 0) return false;
                loadToCompute--; return true;
            case Queue::ComputeToLoad:
                if (computeToLoad == 0) return false;
                computeToLoad--; return true;
            case Queue::ComputeToStore:
                if (computeToStore == 0) return false;
                computeToStore--; return true;
            case Queue::StoreToCompute:
                if (storeToCompute == 0) return false;
                storeToCompute--; return true;
            default: return true;
            }
        };

        auto inc = [&](Queue q) {
            switch (q) {
            case Queue::LoadToCompute: loadToCompute++; break;
            case Queue::ComputeToLoad: computeToLoad++; break;
            case Queue::ComputeToStore: computeToStore++; break;
            case Queue::StoreToCompute: storeToCompute++; break;
            default: break;
            }
        };

        // Walk in program order, updating counters. Record first stuck op and first finish op.
        for (Operation *op : opSnapshot) {
            OpKind k = kindOf(op);

            if (k == OpKind::Finish) {
                if (!finishOp) finishOp = op;
                continue;
            }
            if (k == OpKind::None) continue;

            for (int i = 0; i < 4; i++) {
                Flag f = flags[i];
                if (!readFlag(op, f)) continue;
                anyFlagSet = true;

                Queue q = queueOf(k, f);
                if (q == Queue::None) continue;  // dead flag, already warned in check 1

                bool isWait = (f == Flag::WaitPrev || f == Flag::WaitNext);
                if (isWait) {
                    if (!dec(q, op) && !firstStuckOp)
                        firstStuckOp = op;
                } else {
                    inc(q);
                }
            }
        }

        // no flags anywhere.
        if (!anyFlagSet) {
            module.emitWarning("no dependency flags set anywhere; "
                            "this program will likely hang in the simulator");
        }

        // end balance. Positive -> extra signals, warn. Negative -> extra waits, they block, error.
        auto reportQueue = [&](const char *name, int value) -> LogicalResult {
            if (value > 0) {
                module.emitWarning() << name << " has " << value
                                    << " unconsumed token(s)";
                return success();
            }
            if (value < 0) {
                module.emitError() << name << " has " << -value
                                << " unconsumed wait(s); simulator will block";
                return failure();
            }
            return success();
        };

        bool balanceOk = true;
        balanceOk &= succeeded(reportQueue("LoadToCompute", loadToCompute));
        balanceOk &= succeeded(reportQueue("ComputeToLoad", computeToLoad));
        balanceOk &= succeeded(reportQueue("ComputeToStore", computeToStore));
        balanceOk &= succeeded(reportQueue("StoreToCompute", storeToCompute));

        // stuck op before finish means finish is unreachable.
        if (firstStuckOp && finishOp && firstStuckOp->isBeforeInBlock(finishOp)) {
            module.emitWarning("execution cannot reach vta.finish: "
                            "an earlier op waits on a queue that is never signaled");
        }

        if (!balanceOk)
            signalPassFailure();
    }

//===============================================================================//
//Ucode has to be loaded. This does that
void TransformUcodeToLoadOpPass::runOnOperation() {
    ModuleOp module = getOperation();

    module.walk([&](vta::UcodeOp ucodeOp) {
        OpBuilder builder(ucodeOp);
        builder.setInsertionPointAfter(ucodeOp);
        unsigned int n = ucodeOp.getRecords().size();

        // Builds: vta.load.mov to(uop) sram(0) dram(0) y(1) x(n, n)
        // Flags and pads are left out: absent = false / 0.
        OperationState loadState(ucodeOp.getLoc(), vta::LoadMovOp::getOperationName());
        loadState.addAttribute("to", builder.getIntegerAttr(builder.getIntegerType(32), static_cast<int64_t>(vta::BufId::uop)));
        loadState.addAttribute("SramBase", builder.getIntegerAttr(builder.getIntegerType(16), 0));
        loadState.addAttribute("DramBase", builder.getIntegerAttr(builder.getIntegerType(32), 0));
        loadState.addAttribute("YSize", builder.getIntegerAttr(builder.getIntegerType(16), 1));
        loadState.addAttribute("XSize", builder.getIntegerAttr(builder.getIntegerType(16), n));
        loadState.addAttribute("XStride", builder.getIntegerAttr(builder.getIntegerType(16), n));

        builder.create(loadState);
        //cast everything for safety. If no problems (change at your own peril)
    });
}

//===============================================================================//
//COLLECT UCODE
//Merges every local vta.ucode into one at the top of the function (identical blocks reused, dummy [0, 0, 0] if empty).
//Each op's uop(i, j) is relative to the nearest vta.ucode above it and gets shifted to where that block landed.

// One uop record: [acc, inp, wgt].
using UopRecord = std::array<int64_t, 3>;

// Are these records already in the final ucode, next to each other and in this order? Returns where they start, or -1 if not.
static int64_t findRecords(const llvm::SmallVectorImpl<UopRecord> &finalUcode, llvm::ArrayRef<UopRecord> records) {
    if (records.empty() || records.size() > finalUcode.size()) return -1;          // nothing to find, or can't fit
    for (size_t start = 0; start + records.size() <= finalUcode.size(); start++) { // try each start position
        bool same = true;
        for (size_t i = 0; i < records.size() && same; i++)                        // compare one record at a time
            same = (finalUcode[start + i] == records[i]);
        if (same) return (int64_t)start;                                           // all equal: found here
    }
    return -1;                                                                     // not in the final ucode
}

// Make sure these records are in the final ucode (reuse if already there, else add at the end). Returns where they start.
static int64_t addRecords(llvm::SmallVectorImpl<UopRecord> &finalUcode, llvm::ArrayRef<UopRecord> records) {
    int64_t found = findRecords(finalUcode, records);
    if (found >= 0) return found;                                  // already there: reuse
    int64_t start = finalUcode.size();                             // they will start at the current end
    finalUcode.append(records.begin(), records.end());             // add them, all together
    return start;
}

void TransformCollectUcodePass::runOnOperation() {
    ModuleOp module = getOperation();                                  // the whole file

    llvm::SmallVector<vta::FuncOp> funcs;
    module.walk([&](vta::FuncOp f) { funcs.push_back(f); });          // collect every vta.func in the file

    for (vta::FuncOp func : funcs) {                                   // handle each function on its own
        Block &body = func.getBody().front();                          // the ops inside this function
        OpBuilder builder(func.getContext());                          // tool for creating new ops

        llvm::SmallVector<UopRecord> finalUcode;                       // the one merged list of uops, built up as we go
        int64_t currentStart = -1;                                     // where the nearest vta.ucode above starts in finalUcode; -1 = none seen yet

        llvm::SmallVector<Operation *> ops;
        for (Operation &op : body) ops.push_back(&op);                 // copy the list of ops first, because local ucodes get erased while walking

        for (Operation *op : ops) {                                    // walk the ops top to bottom

            // Local ucode: put its records into finalUcode, remember where they start, remove it.
            if (auto ucode = dyn_cast<vta::UcodeOp>(op)) {
                llvm::SmallVector<UopRecord> records;
                for (Attribute a : ucode.getRecords()) {
                    auto triple = a.cast<ArrayAttr>();
                    records.push_back({triple[0].cast<IntegerAttr>().getInt(),
                                       triple[1].cast<IntegerAttr>().getInt(),
                                       triple[2].cast<IntegerAttr>().getInt()});
                }
                currentStart = addRecords(finalUcode, records);
                ucode.erase();
                continue;
            }

            // A uop index given as an SSA value (legacy ops) cannot be shifted.
            Value bgnOperand, endOperand;
            if (auto g = dyn_cast<vta::GemmOpInterface>(op)) {
                bgnOperand = g.getUopBgnOperand();
                endOperand = g.getUopEndOperand();
            } else if (auto a = dyn_cast<vta::AluOpInterface>(op)) {
                bgnOperand = a.getUopBgnOperand();
                endOperand = a.getUopEndOperand();
            }
            if (bgnOperand || endOperand) {
                op->emitOpError("uop index given as an SSA value cannot be relocated by the ucode pass");
                signalPassFailure();
                return;
            }

            // Low-level op with uop(i, j): shift by where its ucode starts in finalUcode.
            auto bgnAttr = op->getAttrOfType<IntegerAttr>("UopBgn");
            auto endAttr = op->getAttrOfType<IntegerAttr>("UopEnd");
            if (!bgnAttr || !endAttr) continue;                        // no uop fields (loads, stores, comp.nop, ...)

            if (currentStart < 0) {
                op->emitOpError("uses uop(...) but no vta.ucode comes before it");
                signalPassFailure();
                return;
            }
            int64_t bgn = bgnAttr.getValue().getZExtValue() + currentStart;
            int64_t end = endAttr.getValue().getZExtValue() + currentStart;
            op->setAttr("UopBgn", IntegerAttr::get(bgnAttr.getType(), bgn));
            op->setAttr("UopEnd", IntegerAttr::get(endAttr.getType(), end));
        }

        // uop indices are i8 fields: at most 128 records.
        if (finalUcode.size() > 128) {
            func.emitOpError("more than 128 uops after merging (") << finalUcode.size() << ")";
            signalPassFailure();
            return;
        }

        // The one ucode, at the top. Dummy record if nothing needs uops (existing checks require a ucode).
        if (finalUcode.empty()) finalUcode.push_back({0, 0, 0});
        llvm::SmallVector<Attribute> recordAttrs;
        for (const UopRecord &r : finalUcode)
            recordAttrs.push_back(builder.getArrayAttr({builder.getI64IntegerAttr(r[0]),
                                                        builder.getI64IntegerAttr(r[1]),
                                                        builder.getI64IntegerAttr(r[2])}));
        builder.setInsertionPointToStart(&body);
        OperationState st(func.getLoc(), vta::UcodeOp::getOperationName());
        st.addAttribute("Records", builder.getArrayAttr(recordAttrs));
        builder.create(st);
    }
}

//===============================================================================//
//LOWER MATMUL KERNEL
//Each vta.matmul.kernel becomes a local vta.ucode [c column start, a start, b tile] per column of C + one flagless GEMM,
//followed by a copy of the ucode in effect before, so ops below keep it. Runs before collect-ucode.
void TransformLowerMatmulKernelPass::runOnOperation() {
    ModuleOp module = getOperation();                                  // the whole file

    llvm::SmallVector<vta::FuncOp> funcs;
    module.walk([&](vta::FuncOp f) { funcs.push_back(f); });          // collect every vta.func in the file

    for (vta::FuncOp func : funcs) {                                   // handle each function on its own
        Block &body = func.getBody().front();                          // the ops inside this function
        OpBuilder builder(func.getContext());                          // tool for creating new ops
        auto i8  = builder.getIntegerType(8);
        auto i16 = builder.getIntegerType(16);

        vta::UcodeOp currentUcode;                                     // nearest hand-written ucode above; empty = none seen yet
        bool kernelWithoutUcode = false;                               // a kernel was lowered while no ucode was in effect

        llvm::SmallVector<Operation *> ops;
        for (Operation &op : body) ops.push_back(&op);                 // copy the list of ops first, because kernels get replaced while walking

        for (Operation *op : ops) {                                    // walk the ops top to bottom

            // Hand-written ucode: it is the one in effect for the ops below.
            if (auto ucode = dyn_cast<vta::UcodeOp>(op)) {
                currentUcode = ucode;
                continue;
            }

            // A hand-written op with uop(i, j) but no ucode above it would now silently refer to the kernel's ucode.
            if (!isa<vta::MatmulKernelOp>(op) && op->getAttr("UopBgn") && !currentUcode && kernelWithoutUcode) {
                op->emitOpError("uses uop(...) but no vta.ucode comes before it");
                signalPassFailure();
                return;
            }

            auto kernel = dyn_cast<vta::MatmulKernelOp>(op);
            if (!kernel) continue;                                     // everything else untouched

            Location loc = kernel.getLoc();                            // where the kernel is in the source; given to every new op
            builder.setInsertionPoint(kernel);                         // new ops go where the kernel is, in order

            // 1. Number of 16-blocks in each direction (fit in SRAM and step limits checked by the verifier).
            int64_t M = kernel.getM(), K = kernel.getKA(), N = kernel.getN();
            int64_t Mb = (M + 15) / 16, Kb = (K + 15) / 16, Nb = (N + 15) / 16;
            int64_t aSram = kernel.getASram(), bSram = kernel.getBSram(), cSram = kernel.getCSram();

            // 2. Local ucode, one uop per column of C: [where column ni of C starts, A's first column, B tile (0, ni)].
            llvm::SmallVector<Attribute> records;
            for (int64_t ni = 0; ni < Nb; ni++)
                records.push_back(builder.getArrayAttr({builder.getI64IntegerAttr(cSram + ni * Mb * 16),
                                                        builder.getI64IntegerAttr(aSram),
                                                        builder.getI64IntegerAttr(bSram + ni)}));
            OperationState ucodeState(loc, vta::UcodeOp::getOperationName());
            ucodeState.addAttribute("Records", builder.getArrayAttr(records));
            builder.create(ucodeState);

            // 3. The whole multiplication in one GEMM. No flags.
            //    outer: every row of A / C (columns of blocks are consecutive in SRAM, so M rows in a row)
            //    inner: every shared block ki (A jumps a column of blocks, B jumps a block row, C stays)
            //    uops:  every column of C (one uop each)
            OperationState gemmState(loc, vta::CompGemmOp::getOperationName());
            gemmState.addAttribute("UopBgn",       builder.getIntegerAttr(i8,  0));
            gemmState.addAttribute("UopEnd",       builder.getIntegerAttr(i8,  Nb));
            gemmState.addAttribute("IterOut",      builder.getIntegerAttr(i16, M));
            gemmState.addAttribute("IterIn",       builder.getIntegerAttr(i16, Kb));
            gemmState.addAttribute("DstFactorOut", builder.getIntegerAttr(i8,  1));        // next row of C
            gemmState.addAttribute("DstFactorIn",  builder.getIntegerAttr(i8,  0));        // same rows for every ki
            gemmState.addAttribute("SrcFactorOut", builder.getIntegerAttr(i8,  1));        // next row of A
            gemmState.addAttribute("SrcFactorIn",  builder.getIntegerAttr(i8,  Mb * 16));  // next column of A blocks
            gemmState.addAttribute("WgtFactorOut", builder.getIntegerAttr(i8,  0));        // same tile for every row
            gemmState.addAttribute("WgtFactorIn",  builder.getIntegerAttr(i8,  Nb));       // next block row of B
            builder.create(gemmState);

            // Put back the ucode that was in effect, so ops below still refer to it.
            if (currentUcode) {
                OperationState copyState(loc, vta::UcodeOp::getOperationName());
                copyState.addAttribute("Records", currentUcode.getRecordsAttr());
                builder.create(copyState);
            } else {
                kernelWithoutUcode = true;
            }

            kernel.erase();                                            // replaced by ucode + gemm (+ copy)
        }
    }
}

//===============================================================================//
//LOWER MATMUL
//Each vta.matmul becomes loads + reset + one vta.matmul.kernel + stores, all flags inside,
//followed by a copy of the ucode in effect before, so ops below keep it. Sync between matmuls is manual.
void TransformLowerMatmulPass::runOnOperation() {
    ModuleOp module = getOperation();                                  // the whole file

    llvm::SmallVector<vta::FuncOp> funcs;
    module.walk([&](vta::FuncOp f) { funcs.push_back(f); });          // collect every vta.func in the file

    for (vta::FuncOp func : funcs) {                                   // handle each function on its own
        Block &body = func.getBody().front();                          // the ops inside this function
        OpBuilder builder(func.getContext());                          // tool for creating new ops
        auto i8  = builder.getIntegerType(8);
        auto i16 = builder.getIntegerType(16);
        auto i32 = builder.getIntegerType(32);
        auto flag = builder.getUnitAttr();                             // value for a set flag

        vta::UcodeOp currentUcode;                                     // nearest hand-written ucode above; empty = none seen yet
        bool matmulWithoutUcode = false;                               // a matmul was lowered while no ucode was in effect

        llvm::SmallVector<Operation *> ops;
        for (Operation &op : body) ops.push_back(&op);                 // copy the list of ops first, because matmuls get replaced while walking

        for (Operation *op : ops) {                                    // walk the ops top to bottom

            // Hand-written ucode: it is the one in effect for the ops below.
            if (auto ucode = dyn_cast<vta::UcodeOp>(op)) {
                currentUcode = ucode;
                continue;
            }

            // A hand-written op with uop(i, j) but no ucode above it would now silently refer to the matmul's ucode.
            if (!isa<vta::MatmulOp>(op) && op->getAttr("UopBgn") && !currentUcode && matmulWithoutUcode) {
                op->emitOpError("uses uop(...) but no vta.ucode comes before it");
                signalPassFailure();
                return;
            }

            auto matmul = dyn_cast<vta::MatmulOp>(op);
            if (!matmul) continue;                                     // everything else untouched

            Location loc = matmul.getLoc();                            // where the matmul is in the source; given to every new op
            builder.setInsertionPoint(matmul);                         // new ops go where the matmul is, in order

            // 1. Number of 16-blocks in each direction (fit in SRAM and step limits checked by the verifier).
            int64_t M = matmul.getM(), K = matmul.getKA(), N = matmul.getN();
            int64_t Mb = (M + 15) / 16, Kb = (K + 15) / 16, Nb = (N + 15) / 16;
            int64_t aDram = matmul.getADram(), bDram = matmul.getBDram(), cDram = matmul.getCDram();

            // 2. SRAM address of each block.
            auto inpRow  = [&](int64_t mi, int64_t ki) { return (ki * Mb + mi) * 16; };   // A: columns first, 16 rows per block
            auto wgtTile = [&](int64_t ki, int64_t ni) { return ki * Nb + ni; };          // B: rows first, 1 tile per block
            auto accRow  = [&](int64_t mi, int64_t ni) { return (ni * Mb + mi) * 16; };   // C: columns first, 16 rows per block

            // 3. Loads: one per column of A, one for all of B. The last one tells compute the data is ready.
            auto loadMov = [&](vta::BufId to, int64_t sram, int64_t dram, int64_t y, int64_t xSize, int64_t xStride) {
                OperationState st(loc, vta::LoadMovOp::getOperationName());
                st.addAttribute("to",       builder.getIntegerAttr(i32, static_cast<int64_t>(to)));
                st.addAttribute("SramBase", builder.getIntegerAttr(i16, sram));
                st.addAttribute("DramBase", builder.getIntegerAttr(i32, dram));
                st.addAttribute("YSize",    builder.getIntegerAttr(i16, y));
                st.addAttribute("XSize",    builder.getIntegerAttr(i16, xSize));
                st.addAttribute("XStride",  builder.getIntegerAttr(i16, xStride));
                return builder.create(st);
            };
            for (int64_t ki = 0; ki < Kb; ki++)
                loadMov(vta::BufId::inp, inpRow(0, ki), aDram + ki, M, 1, Kb);
            Operation *wgtLoad = loadMov(vta::BufId::wgt, 0, bDram, 1, Kb * Nb, Kb * Nb);
            wgtLoad->setAttr("push_comp", flag);

            // 4. Reset's own local ucode: one uop on acc row 0, stepped by the loop.
            OperationState ucodeState(loc, vta::UcodeOp::getOperationName());
            ucodeState.addAttribute("Records", builder.getArrayAttr({
                builder.getArrayAttr({builder.getI64IntegerAttr(0),
                                      builder.getI64IntegerAttr(0),
                                      builder.getI64IntegerAttr(0)})}));
            builder.create(ucodeState);

            // 5. Zero all of C, after the loads: uop 0 (acc row 0), stepped over every ACC row C uses.
            OperationState rstState(loc, vta::CompRstOp::getOperationName());
            rstState.addAttribute("UopBgn",       builder.getIntegerAttr(i8,  0));
            rstState.addAttribute("UopEnd",       builder.getIntegerAttr(i8,  1));
            rstState.addAttribute("IterOut",      builder.getIntegerAttr(i16, Nb * Mb * 16));
            rstState.addAttribute("IterIn",       builder.getIntegerAttr(i16, 1));
            rstState.addAttribute("DstFactorOut", builder.getIntegerAttr(i8,  1));              // next ACC row
            rstState.addAttribute("DstFactorIn",  builder.getIntegerAttr(i8,  0));
            rstState.addAttribute("pop_load",     flag);
            builder.create(rstState);

            // 6. The whole multiplication: one kernel on the SRAM layout above (lowered by lower-matmul-kernel).
            OperationState kState(loc, vta::MatmulKernelOp::getOperationName());
            kState.addAttribute("ASram", builder.getIntegerAttr(i16, inpRow(0, 0)));
            kState.addAttribute("M",     builder.getIntegerAttr(i16, M));
            kState.addAttribute("KA",    builder.getIntegerAttr(i16, K));
            kState.addAttribute("BSram", builder.getIntegerAttr(i16, wgtTile(0, 0)));
            kState.addAttribute("KB",    builder.getIntegerAttr(i16, K));
            kState.addAttribute("N",     builder.getIntegerAttr(i16, N));
            kState.addAttribute("CSram", builder.getIntegerAttr(i16, accRow(0, 0)));
            builder.create(kState);

            // Kernel carries no flags: tell the store core C is ready.
            OperationState nopStore(loc, vta::CompNopOp::getOperationName());
            nopStore.addAttribute("push_store", flag);
            builder.create(nopStore);

            // 7. Stores: one per column of C. First waits for compute, last tells compute it is done.
            for (int64_t ni = 0; ni < Nb; ni++) {
                OperationState st(loc, vta::StoreMovOp::getOperationName());
                st.addAttribute("SramBase",     builder.getIntegerAttr(i16, accRow(0, ni)));
                st.addAttribute("DramBase",     builder.getIntegerAttr(i32, cDram + ni));
                st.addAttribute("StoreYSize",   builder.getIntegerAttr(i16, M));
                st.addAttribute("XSize",        builder.getIntegerAttr(i16, 1));
                st.addAttribute("StoreXStride", builder.getIntegerAttr(i16, Nb));
                if (ni == 0)      st.addAttribute("pop_comp",  flag);
                if (ni == Nb - 1) st.addAttribute("push_comp", flag);
                builder.create(st);
            }

            // 8. Wait for the stores before anything after the matmul runs on the compute core.
            OperationState nopWait(loc, vta::CompNopOp::getOperationName());
            nopWait.addAttribute("pop_store", flag);
            builder.create(nopWait);

            // Put back the ucode that was in effect, so ops below still refer to it.
            if (currentUcode) {
                OperationState copyState(loc, vta::UcodeOp::getOperationName());
                copyState.addAttribute("Records", currentUcode.getRecordsAttr());
                builder.create(copyState);
            } else {
                matmulWithoutUcode = true;
            }

            matmul.erase();                                            // replaced by everything above
        }
    }
}

//===============================================================================//
//LOWER FC
//Each vta.fc becomes loads + (bias loads or reset) + one vta.matmul.kernel + shift/clamp/ReLU + stores, all flags inside,
//followed by a copy of the ucode in effect before, so ops below keep it. Same SRAM layout as vta.matmul. Runs before lower-matmul-kernel.
void TransformLowerFcPass::runOnOperation() {
    ModuleOp module = getOperation();                                  // the whole file

    llvm::SmallVector<vta::FuncOp> funcs;
    module.walk([&](vta::FuncOp f) { funcs.push_back(f); });          // collect every vta.func in the file

    for (vta::FuncOp func : funcs) {                                   // handle each function on its own
        Block &body = func.getBody().front();                          // the ops inside this function
        OpBuilder builder(func.getContext());                          // tool for creating new ops
        auto i8  = builder.getIntegerType(8);
        auto i16 = builder.getIntegerType(16);
        auto i32 = builder.getIntegerType(32);
        auto flag = builder.getUnitAttr();                             // value for a set flag

        vta::UcodeOp currentUcode;                                     // nearest ucode above; empty = none seen yet
        bool fcWithoutUcode = false;                                   // an fc was lowered while no ucode was in effect

        llvm::SmallVector<Operation *> ops;
        for (Operation &op : body) ops.push_back(&op);                 // copy the list of ops first, because fcs get replaced while walking

        for (Operation *op : ops) {                                    // walk the ops top to bottom

            // Ucode: it is the one in effect for the ops below.
            if (auto ucode = dyn_cast<vta::UcodeOp>(op)) {
                currentUcode = ucode;
                continue;
            }

            // An op with uop(i, j) but no ucode above it would now silently refer to the fc's ucode.
            if (!isa<vta::FcOp>(op) && op->getAttr("UopBgn") && !currentUcode && fcWithoutUcode) {
                op->emitOpError("uses uop(...) but no vta.ucode comes before it");
                signalPassFailure();
                return;
            }

            auto fc = dyn_cast<vta::FcOp>(op);
            if (!fc) continue;                                         // everything else untouched

            Location loc = fc.getLoc();                                // where the fc is in the source; given to every new op
            builder.setInsertionPoint(fc);                             // new ops go where the fc is, in order

            // 1. Number of 16-blocks in each direction (fit in SRAM and step limits checked by the verifier).
            int64_t M = fc.getM(), K = fc.getKX(), N = fc.getN();
            int64_t Mb = (M + 15) / 16, Kb = (K + 15) / 16, Nb = (N + 15) / 16;
            int64_t xDram = fc.getXDram(), wDram = fc.getWDram(), oDram = fc.getODram();
            int64_t accRows = Nb * Mb * 16;                            // every ACC row out uses (incl. padding rows)

            // 2. SRAM address of each block (same layout as vta.matmul).
            auto inpRow  = [&](int64_t mi, int64_t ki) { return (ki * Mb + mi) * 16; };   // x: columns first, 16 rows per block
            auto accRow  = [&](int64_t mi, int64_t ni) { return (ni * Mb + mi) * 16; };   // out: columns first, 16 rows per block

            // 3. Loads: one per column of x, one for all of W. The last one tells compute the data is ready.
            auto loadMov = [&](vta::BufId to, int64_t sram, int64_t dram, int64_t y, int64_t xSize, int64_t xStride) {
                OperationState st(loc, vta::LoadMovOp::getOperationName());
                st.addAttribute("to",       builder.getIntegerAttr(i32, static_cast<int64_t>(to)));
                st.addAttribute("SramBase", builder.getIntegerAttr(i16, sram));
                st.addAttribute("DramBase", builder.getIntegerAttr(i32, dram));
                st.addAttribute("YSize",    builder.getIntegerAttr(i16, y));
                st.addAttribute("XSize",    builder.getIntegerAttr(i16, xSize));
                st.addAttribute("XStride",  builder.getIntegerAttr(i16, xStride));
                return builder.create(st);
            };
            for (int64_t ki = 0; ki < Kb; ki++)
                loadMov(vta::BufId::inp, inpRow(0, ki), xDram + ki, M, 1, Kb);
            Operation *wgtLoad = loadMov(vta::BufId::wgt, 0, wDram, 1, Kb * Nb, Kb * Nb);
            wgtLoad->setAttr("push_comp", flag);

            // Local ucode with one uop on acc row 0, for the reset and the ALU steps.
            auto rowUcode = [&]() {
                OperationState st(loc, vta::UcodeOp::getOperationName());
                st.addAttribute("Records", builder.getArrayAttr({
                    builder.getArrayAttr({builder.getI64IntegerAttr(0),
                                          builder.getI64IntegerAttr(0),
                                          builder.getI64IntegerAttr(0)})}));
                builder.create(st);
            };

            // 4. Starting value of out in ACC.
            if (auto bDram = fc.getBDram()) {
                // Bias: block ni of b copied into all M rows of column ni (stride 0 = same DRAM element every row).
                // Runs on compute while the load core still loads x and W; ACC loads cannot wait for the load core.
                for (int64_t ni = 0; ni < Nb; ni++)
                    loadMov(vta::BufId::acc32, accRow(0, ni), *bDram + ni, M, 1, 0);

                // Wait for x and W.
                OperationState nopLoad(loc, vta::CompNopOp::getOperationName());
                nopLoad.addAttribute("pop_load", flag);
                builder.create(nopLoad);
            } else {
                // No bias: zero all of out, after the loads: uop 0 (acc row 0), stepped over every ACC row out uses.
                rowUcode();
                OperationState rstState(loc, vta::CompRstOp::getOperationName());
                rstState.addAttribute("UopBgn",       builder.getIntegerAttr(i8,  0));
                rstState.addAttribute("UopEnd",       builder.getIntegerAttr(i8,  1));
                rstState.addAttribute("IterOut",      builder.getIntegerAttr(i16, accRows));
                rstState.addAttribute("IterIn",       builder.getIntegerAttr(i16, 1));
                rstState.addAttribute("DstFactorOut", builder.getIntegerAttr(i8,  1));          // next ACC row
                rstState.addAttribute("DstFactorIn",  builder.getIntegerAttr(i8,  0));
                rstState.addAttribute("pop_load",     flag);
                builder.create(rstState);
            }

            // 5. out += x . W^T: one kernel on the SRAM layout above (lowered by lower-matmul-kernel).
            OperationState kState(loc, vta::MatmulKernelOp::getOperationName());
            kState.addAttribute("ASram", builder.getIntegerAttr(i16, 0));
            kState.addAttribute("M",     builder.getIntegerAttr(i16, M));
            kState.addAttribute("KA",    builder.getIntegerAttr(i16, K));
            kState.addAttribute("BSram", builder.getIntegerAttr(i16, 0));
            kState.addAttribute("KB",    builder.getIntegerAttr(i16, K));
            kState.addAttribute("N",     builder.getIntegerAttr(i16, N));
            kState.addAttribute("CSram", builder.getIntegerAttr(i16, 0));
            builder.create(kState);

            // 6. Requantize + activation on every ACC row: shift, clamp top at 127, clamp bottom at 0 (relu) or -128.
            auto aluImm = [&](StringRef opName, int64_t imm) {
                OperationState st(loc, opName);
                st.addAttribute("UopBgn",       builder.getIntegerAttr(i8,  0));
                st.addAttribute("UopEnd",       builder.getIntegerAttr(i8,  1));
                st.addAttribute("IterOut",      builder.getIntegerAttr(i16, accRows));
                st.addAttribute("IterIn",       builder.getIntegerAttr(i16, 1));
                st.addAttribute("DstFactorOut", builder.getIntegerAttr(i8,  1));                // next ACC row
                st.addAttribute("DstFactorIn",  builder.getIntegerAttr(i8,  0));
                st.addAttribute("SrcFactorOut", builder.getIntegerAttr(i8,  0));                // unused with imm
                st.addAttribute("SrcFactorIn",  builder.getIntegerAttr(i8,  0));
                st.addAttribute("Imm",          builder.getIntegerAttr(i16, imm));
                builder.create(st);
            };
            rowUcode();                                                // own ucode: correct with or without bias
            if (auto shift = fc.getShift())
                aluImm(vta::CompShfOp::getOperationName(), *shift);    // value >> s
            aluImm(vta::CompMinOp::getOperationName(), 127);           // top of int8
            aluImm(vta::CompMaxOp::getOperationName(), fc.getRelu() ? 0 : -128);   // ReLU or bottom of int8

            // ALU steps carry no flags: tell the store core out is ready.
            OperationState nopStore(loc, vta::CompNopOp::getOperationName());
            nopStore.addAttribute("push_store", flag);
            builder.create(nopStore);

            // 7. Stores: one per column of out. First waits for compute, last tells compute it is done.
            for (int64_t ni = 0; ni < Nb; ni++) {
                OperationState st(loc, vta::StoreMovOp::getOperationName());
                st.addAttribute("SramBase",     builder.getIntegerAttr(i16, accRow(0, ni)));
                st.addAttribute("DramBase",     builder.getIntegerAttr(i32, oDram + ni));
                st.addAttribute("StoreYSize",   builder.getIntegerAttr(i16, M));
                st.addAttribute("XSize",        builder.getIntegerAttr(i16, 1));
                st.addAttribute("StoreXStride", builder.getIntegerAttr(i16, Nb));
                if (ni == 0)      st.addAttribute("pop_comp",  flag);
                if (ni == Nb - 1) st.addAttribute("push_comp", flag);
                builder.create(st);
            }

            // 8. Wait for the stores before anything after the fc runs on the compute core.
            OperationState nopWait(loc, vta::CompNopOp::getOperationName());
            nopWait.addAttribute("pop_store", flag);
            builder.create(nopWait);

            // Put back the ucode that was in effect, so ops below still refer to it.
            if (currentUcode) {
                OperationState copyState(loc, vta::UcodeOp::getOperationName());
                copyState.addAttribute("Records", currentUcode.getRecordsAttr());
                builder.create(copyState);
            } else {
                fcWithoutUcode = true;
            }

            fc.erase();                                                // replaced by everything above
        }
    }
}


} // close anonymous namespace

//========================================================================================================================//
//                                        //PASSES POINTERS
//========================================================================================================================//

//===============================================================================//
std::unique_ptr<::mlir::Pass> createCheckStructurePass() {
    CheckStructurePass *pass = new CheckStructurePass();
    return std::unique_ptr<Pass>(pass);
}
//===============================================================================//
std::unique_ptr<::mlir::Pass> createCheckUcodePass() {
    CheckUcodePass *pass = new CheckUcodePass();
    return std::unique_ptr<Pass>(pass);
}

//===============================================================================//
std::unique_ptr<::mlir::Pass> createCheckDependancyPass() {
    CheckDependancyPass *pass = new CheckDependancyPass();
    return std::unique_ptr<Pass>(pass);
}

//===============================================================================//
std::unique_ptr<::mlir::Pass> createTransformUcodeToLoadOpPass() {
    TransformUcodeToLoadOpPass *pass = new TransformUcodeToLoadOpPass();
    return std::unique_ptr<Pass>(pass);
}

//===============================================================================//
std::unique_ptr<::mlir::Pass> createTransformCollectUcodePass() {
    TransformCollectUcodePass *pass = new TransformCollectUcodePass();
    return std::unique_ptr<Pass>(pass);
}

//===============================================================================//
std::unique_ptr<::mlir::Pass> createTransformLowerMatmulKernelPass() {
    TransformLowerMatmulKernelPass *pass = new TransformLowerMatmulKernelPass();
    return std::unique_ptr<Pass>(pass);
}

//===============================================================================//
std::unique_ptr<::mlir::Pass> createTransformLowerMatmulPass() {
    TransformLowerMatmulPass *pass = new TransformLowerMatmulPass();
    return std::unique_ptr<Pass>(pass);
}

//===============================================================================//
std::unique_ptr<::mlir::Pass> createTransformLowerFcPass() {
    TransformLowerFcPass *pass = new TransformLowerFcPass();
    return std::unique_ptr<Pass>(pass);
}
//========================================================================================================//
} // close mlir::vta
} // close namespace mlir