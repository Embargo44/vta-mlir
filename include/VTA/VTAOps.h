//===- VTAOps.h - VTA dialect ops -----------------*- C++ -*-===//
//
// This file is licensed under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef VTA_VTAOPS_H
#define VTA_VTAOPS_H

#include "VTA/CustomHardwareDescription.h"

#include "mlir/IR/BuiltinAttributes.h"
#include "mlir/IR/BuiltinTypes.h"
#include "mlir/IR/Dialect.h"
#include "mlir/IR/OpDefinition.h"
#include "mlir/IR/SymbolTable.h"
#include "mlir/Interfaces/InferTypeOpInterface.h"
#include "mlir/Interfaces/SideEffectInterfaces.h"

#include "VTA/VTAInterfaces.h.inc"

// Enum attributes (BufId), generated from VTAOps.td.
#include "VTA/VTAEnums.h.inc"

#define GET_OP_CLASSES
#include "VTA/VTAOps.h.inc"

#endif // VTA_VTAOPS_H
