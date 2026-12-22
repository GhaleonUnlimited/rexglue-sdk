/**
 * @file        codegen/phase_discover.cpp
 * @brief       Discover phase: iterative function block discovery
 *
 * @copyright   Copyright (c) 2026 Tom Clay <tomc@tctechstuff.com>
 *              All rights reserved.
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 */

#include "codegen_flags.h"
#include "decoded_binary.h"
#include <rex/codegen/function_scanner.h>

#include <algorithm>
#include <array>
#include <bitset>
#include <unordered_set>

#include <rex/codegen/phases.h>
#include "phase_helpers.h"

#include <rex/codegen/vtable_scanner.h>
#include <rex/logging.h>

#include "codegen_logging.h"
#include <rex/memory/utils.h>

#include <ppc.h>

using rex::codegen::ppc::Opcode;
using rex::memory::load_and_swap;

namespace rex::codegen {

namespace {

//=============================================================================
// Discover Phase: iterative function block discovery
//=============================================================================

void discoverFunction(CodegenContext& ctx, uint32_t funcAddr,
                      const std::unordered_set<uint32_t>& knownFunctions) {
  auto& graph = ctx.graph;
  auto& binary = ctx.binary();
  auto& decoded = ctx.decoded();

  auto* node = graph.getFunction(funcAddr);
  if (!node)
    return;

  // Skip if already discovered
  if (!node->canDiscover()) {
    REXCODEGEN_TRACE("Analyze: function 0x{:08X} already discovered, skipping", funcAddr);
    return;
  }

  // Imports don't need block discovery
  if (node->isImport()) {
    node->discoverAsImport();
    return;
  }

  REXCODEGEN_TRACE("Analyze: discovering function 0x{:08X} ({})", funcAddr, node->name());

  // Lookup pdataSize for exception handler boundary
  uint32_t pdataSize = 0;

  // For CONFIG functions: use only the explicitly declared size (if any)
  // If no size specified (size=0), let discovery find natural boundaries via region
  // Don't inherit PDATA sizes for CONFIG functions - they're user hints for entry points
  if (node->authority() == FunctionAuthority::CONFIG) {
    pdataSize = node->size();  // 0 if not specified, which is correct
    REXCODEGEN_TRACE("Analyze: 0x{:08X} is CONFIG, using declared size={}", funcAddr, pdataSize);
  } else {
    // For non-CONFIG functions, use PDATA size if available
    auto pdataIt = ctx.scan.pdataSizes.find(funcAddr);
    if (pdataIt != ctx.scan.pdataSizes.end()) {
      pdataSize = pdataIt->second;
      REXCODEGEN_TRACE("Analyze: 0x{:08X} using PDATA size={}", funcAddr, pdataSize);
    }
  }

  // Find the code region containing this function
  const CodeRegion* region = nullptr;
  for (const auto& r : ctx.scan.codeRegions) {
    if (r.contains(funcAddr)) {
      region = &r;
      break;
    }
  }
  if (!region) {
    REXCODEGEN_WARN("Analyze: function 0x{:08X} not in any code region", funcAddr);
    return;
  }

  // Pass pdataSize so forward branches within function extent are correctly identified
  auto result = discoverBlocks(decoded, funcAddr, *region, knownFunctions, pdataSize,
                               &ctx.Config().switchTables, &ctx.Config().noReturnFunctions);

  if (result.blocks.empty()) {
    REXCODEGEN_WARN("Analyze: no blocks found for function 0x{:08X}", funcAddr);
    return;
  }

  // snooper the function with the discovered blocks and instructions
  node->discover(std::move(result.blocks), std::move(result.instructions),
                 std::move(result.labels));

  // Add jump tables (targets become labels in the function)
  for (const auto& jt : result.jumpTables) {
    graph.addJumpTableToFunction(funcAddr, jt);
  }

  // Register external call targets as new functions (bl only, not b)
  for (uint32_t target : result.externalCalls) {
    if (!graph.isEntryPoint(target) && !graph.isImport(target)) {
      if (binary.isInImportExportRange(target)) {
        continue;
      }
      graph.addFunction(target, 4, FunctionAuthority::DISCOVERED, true);
    }
  }

  // Add unresolved branches for later resolution
  for (const auto& branch : result.unresolvedBranches) {
    graph.addUnresolvedJumpToFunction(funcAddr, branch.site, branch.target, branch.isCall,
                                      branch.isConditional);
  }

  // Scan exception handler regions for branches not in discovered blocks
  if (pdataSize > 0) {
    std::unordered_set<uint32_t> discoveredAddrs;
    for (const auto& block : result.blocks) {
      for (uint32_t addr = block.base; addr < block.base + block.size; addr += 4) {
        discoveredAddrs.insert(addr);
      }
    }

    uint32_t pdataEnd = funcAddr + pdataSize;
    const uint8_t* funcData = binary.translate(funcAddr);
    if (funcData) {
      for (uint32_t offset = 0; offset < pdataSize; offset += 4) {
        uint32_t site = funcAddr + offset;

        // Skip if already discovered by normal control flow
        if (discoveredAddrs.count(site))
          continue;

        // Skip if marked invalid
        auto invalidIt = ctx.analysisState().invalidInstructions.find(site);
        if (invalidIt != ctx.analysisState().invalidInstructions.end()) {
          continue;
        }

        uint32_t insn = load_and_swap<uint32_t>(funcData + offset);
        uint32_t opcode = PPC_OP(insn);

        if (opcode != PPC_OP_B && opcode != PPC_OP_BC)
          continue;

        uint32_t target = 0;
        bool isCall = PPC_BL(insn);
        bool isAbsolute = PPC_BA(insn);

        if (opcode == PPC_OP_B) {
          int32_t branchOffset = PPC_BI(insn);
          target = isAbsolute ? static_cast<uint32_t>(branchOffset) : site + branchOffset;
        } else {
          int32_t branchOffset = PPC_BD(insn);
          target = isAbsolute ? static_cast<uint32_t>(branchOffset) : site + branchOffset;
        }

        // Skip internal jumps within pdata region
        if (!isCall && target >= funcAddr && target < pdataEnd) {
          continue;
        }

        graph.addUnresolvedJumpToFunction(funcAddr, site, target, isCall, false);

        // Register call targets as new functions
        if (isCall && !graph.isEntryPoint(target) && !graph.isImport(target)) {
          if (binary.isInImportExportRange(target)) {
            continue;
          }
          graph.addFunction(target, 4, FunctionAuthority::DISCOVERED, true);
        }
      }
    }
  }
}

void discoverAllFunctions(CodegenContext& ctx) {
  REXCODEGEN_TRACE("Analyze: starting iterative discovery...");

  auto& graph = ctx.graph;
  auto& binary = ctx.binary();

  // Iterative discovery
  size_t iteration = 0;
  size_t lastFunctionCount = 0;
  const size_t maxIterations = REXCVAR_GET(max_discovery_iterations);

  while (iteration < maxIterations) {
    iteration++;

    size_t currentFunctionCount = graph.functionCount();
    if (currentFunctionCount == lastFunctionCount && iteration > 1) {
      REXCODEGEN_DEBUG("Analyze: fixed point at iteration {} ({} functions)", iteration,
                       currentFunctionCount);
      break;
    }

    lastFunctionCount = currentFunctionCount;

    auto knownFunctions = buildKnownFunctions(graph);
    if (discoverPendingFunctions(ctx, knownFunctions) == 0) {
      break;
    }
  }

  REXCODEGEN_TRACE("Analyze: {} functions after call graph expansion", graph.functionCount());

  // VTable scanning
  {
    VTableScanner vtScanner(binary);
    auto vtables = vtScanner.scan();

    size_t newFunctions = 0;

    for (const auto& vt : vtables) {
      for (size_t i = 0; i < vt.slots.size(); i++) {
        uint32_t funcAddr = vt.slots[i];

        if (graph.isEntryPoint(funcAddr))
          continue;
        if (binary.isInImportExportRange(funcAddr))
          continue;

        graph.addFunction(funcAddr, 4, FunctionAuthority::VTABLE, true);
        newFunctions++;
      }
    }

    REXCODEGEN_TRACE("Analyze: VTable scan found {} vtables, {} new functions", vtables.size(),
                     newFunctions);

    // Continue discovery for vtable functions
    if (newFunctions > 0) {
      size_t vtableIteration = 0;
      const size_t maxVtableIterations = REXCVAR_GET(max_vtable_iterations);

      while (vtableIteration < maxVtableIterations) {
        vtableIteration++;

        auto knownFunctions = buildKnownFunctions(graph);
        if (discoverPendingFunctions(ctx, knownFunctions) == 0)
          break;

        if (graph.functionCount() == lastFunctionCount)
          break;
        lastFunctionCount = graph.functionCount();
      }
    }
  }

  REXCODEGEN_TRACE("Analyze: {} total functions after vtable scan", graph.functionCount());
}

//=============================================================================
// Pointer scans: functions only ever reached through a pointer
//=============================================================================

/// Discover pending functions until no new ones appear.
void discoverUntilStable(CodegenContext& ctx) {
  const size_t maxIterations = REXCVAR_GET(max_vtable_iterations);
  for (size_t iteration = 0; iteration < maxIterations; iteration++) {
    auto knownFunctions = buildKnownFunctions(ctx.graph);
    if (discoverPendingFunctions(ctx, knownFunctions) == 0)
      break;
  }
}

/// A code address that may start a function: aligned, in a code region,
/// not an import thunk, not already a function, and not a null/invalid word.
bool isCandidateEntry(CodegenContext& ctx, uint32_t value) {
  if (value == 0 || (value & 0x3) != 0)
    return false;
  auto& decoded = ctx.decoded();
  if (!decoded.regionContaining(value))
    return false;
  if (ctx.binary().isInImportExportRange(value))
    return false;
  if (ctx.graph.isEntryPoint(value))
    return false;
  auto* insn = decoded.get(value);
  return insn && !isInvalid(*insn);
}

/// Code addresses stored in data sections: vtables the RTTI scanner missed,
/// callback tables, thread entry tables.
///
/// MSVC C++ EH tables (IP-to-state maps, unwind maps) also hold code
/// addresses, but those point into the middle of functions. With
/// data_pointer_skip_interior, an address inside a known function's extent
/// (its blocks, or its PDATA range for code only EH reaches) is skipped.
void dataPointerScan(CodegenContext& ctx) {
  auto& graph = ctx.graph;
  const bool skipInterior = REXCVAR_GET(data_pointer_skip_interior);

  size_t found = 0;
  size_t interior = 0;
  for (const auto& sec : ctx.binary().sections()) {
    if (sec.executable || !sec.data)
      continue;
    for (size_t offset = 0; offset + 4 <= sec.size; offset += 4) {
      uint32_t value = load_and_swap<uint32_t>(sec.data + offset);
      if (!isCandidateEntry(ctx, value))
        continue;
      if (skipInterior && graph.getFunctionContaining(value)) {
        interior++;
        continue;
      }
      graph.addFunction(value, 4, FunctionAuthority::VTABLE, true);
      found++;
    }
  }

  REXCODEGEN_INFO("dataPointerScan: {} new functions ({} interior addresses skipped)", found,
                  interior);
  if (found > 0)
    discoverUntilStable(ctx);
}

/// Code addresses built in registers with lis + addi/ori: callbacks the game
/// registers at runtime and only ever calls indirectly.
///
/// A lis only pairs with an addi/ori on the same straight-line path, so the
/// tracked values are dropped at every terminator, the volatile registers at
/// every call, and a register as soon as an addi/ori overwrites it with
/// something else. A result inside a known function, or between the same two
/// function entries as the instruction building it, is a local label (jump
/// table base, catch continuation), not an entry.
void codePointerScan(CodegenContext& ctx) {
  auto& graph = ctx.graph;
  auto& decoded = ctx.decoded();

  std::vector<uint32_t> entries;
  entries.reserve(graph.functionCount());
  for (const auto& [addr, node] : graph.functions())
    entries.push_back(addr);
  std::sort(entries.begin(), entries.end());
  auto entryAtOrBelow = [&](uint32_t addr) -> uint32_t {
    auto it = std::upper_bound(entries.begin(), entries.end(), addr);
    return it == entries.begin() ? 0 : *std::prev(it);
  };
  auto isLocalLabel = [&](uint32_t target, uint32_t site) {
    return graph.getFunctionContaining(target) != nullptr ||
           entryAtOrBelow(target) == entryAtOrBelow(site);
  };

  std::array<uint32_t, 32> hi{};
  std::bitset<32> known;

  size_t found = 0;
  auto consider = [&](uint32_t target, uint32_t site) {
    if (!isCandidateEntry(ctx, target) || isLocalLabel(target, site))
      return;
    graph.addFunction(target, 4, FunctionAuthority::DISCOVERED, true);
    found++;
  };

  for (const auto& region : decoded.codeRegions()) {
    known.reset();
    for (uint32_t addr = region.start; addr < region.end; addr += 4) {
      auto* insn = decoded.get(addr);
      if (!insn)
        continue;

      if (isTerminator(*insn)) {
        known.reset();
        continue;
      }
      if (isCall(*insn)) {
        known.reset(0);
        for (int r = 3; r <= 12; ++r)
          known.reset(r);
        continue;
      }

      switch (insn->opcode) {
        case Opcode::lis: {
          uint8_t rt = insn->D.RT;
          hi[rt] = static_cast<uint32_t>(static_cast<int16_t>(insn->D.d)) << 16;
          known.set(rt);
          break;
        }
        case Opcode::addi: {  // addi rT,rA,SIMM
          uint8_t rt = insn->D.RT;
          uint8_t ra = insn->D.RA;
          if (ra != 0 && known.test(ra))
            consider(hi[ra] + static_cast<int16_t>(insn->D.d), addr);
          if (rt != ra || ra == 0)
            known.reset(rt);
          break;
        }
        case Opcode::ori: {  // ori rA,rS,UIMM: source in the RT/RS field
          uint8_t rs = insn->D.RT;
          uint8_t ra = insn->D.RA;
          if (known.test(rs))
            consider(hi[rs] | static_cast<uint16_t>(insn->D.d), addr);
          if (ra != rs)
            known.reset(ra);
          break;
        }
        default:
          break;
      }
    }
  }

  REXCODEGEN_INFO("codePointerScan: {} new functions", found);
  if (found > 0)
    discoverUntilStable(ctx);
}

}  // anonymous namespace

void pointerScans(CodegenContext& ctx) {
  if (!ctx.hasDecoded())
    return;
  dataPointerScan(ctx);
  if (REXCVAR_GET(code_pointer_scan))
    codePointerScan(ctx);
}

/// Discover blocks for all pending functions (shared helper, declared in phase_helpers.h).
size_t discoverPendingFunctions(CodegenContext& ctx,
                                const std::unordered_set<uint32_t>& knownFunctions) {
  std::vector<uint32_t> pending;
  for (const auto& [addr, node] : ctx.graph.functions()) {
    if (node->canDiscover()) {
      pending.push_back(addr);
    }
  }
  for (uint32_t funcAddr : pending) {
    discoverFunction(ctx, funcAddr, knownFunctions);
  }
  return pending.size();
}

namespace phases {

VoidResult Discover(CodegenContext& ctx, ProgressReporter* reporter) {
  (void)reporter;
  discoverAllFunctions(ctx);
  return Ok();
}

}  // namespace phases

}  // namespace rex::codegen
