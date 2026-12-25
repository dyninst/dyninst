/*
 * See the dyninst/COPYRIGHT file for copyright information.
 *
 * We provide the Paradyn Tools (below described as "Paradyn")
 * on an AS IS basis, and do not warrant its validity or performance.
 * We reserve the right to update, modify, or discontinue this
 * software at any time.  We shall have no obligation to supply such
 * updates or modifications or any other form of support to you.
 *
 * By your use of Paradyn, you understand and agree that we (or any
 * other person or entity with proprietary rights in Paradyn) are
 * under no obligation to provide either maintenance services,
 * update services, notices of latent defects, or correction of
 * defects for Paradyn.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

/* Generated from AMD's GFX950 machine-readable ISA specification. Do not edit. */

#ifndef AMDGPU_GFX950_ENCODING_H
#define AMDGPU_GFX950_ENCODING_H

#include <stdint.h>

namespace Dyninst { namespace amdgpu_gfx950 {
namespace detail {

// Not described here: formats with no single set of fixed bits.
// ENC_VOP3PX2

enum Format : uint8_t {
  ENC_SOP1,
  ENC_SOPC,
  ENC_SOPP,
  ENC_SOPK,
  ENC_SOP2,
  ENC_SMEM,
  ENC_VOP1,
  ENC_VOPC,
  ENC_VOP2,
  ENC_VOP3P,
  ENC_VOP3,
  ENC_DS,
  ENC_MUBUF,
  ENC_MTBUF,
  ENC_FLAT,
  ENC_FLAT_GLBL,
  ENC_FLAT_SCRATCH,
  SOP1_INST_LITERAL,
  SOP2_INST_LITERAL,
  SOPC_INST_LITERAL,
  SOPK_INST_LITERAL,
  VOP1_INST_LITERAL,
  VOP1_VOP_DPP,
  VOP1_VOP_SDWA,
  VOP2_INST_LITERAL,
  VOP2_VOP_DPP,
  VOP2_VOP_SDWA,
  VOP2_VOP_SDWA_SDST_ENC,
  VOP3_SDST_ENC,
  VOP3P_MFMA,
  VOPC_INST_LITERAL,
  VOPC_VOP_SDWA_SDST_ENC,
  NUM_FORMATS
};

enum Field : uint8_t {
  ABID,
  ABS,
  ACC,
  ACC_CD,
  ADDR,
  BANK_MASK,
  BLGP,
  BOUND_CTRL,
  CBSZ,
  CLAMP,
  DATA,
  DATA0,
  DATA1,
  DFMT,
  DPP_CTRL,
  DST_SEL,
  DST_UNUSED,
  ENCODING,
  GDS,
  GLC,
  IDXEN,
  IMM,
  LDS,
  LITERAL,
  NEG,
  NEG_HI,
  NFMT,
  NT,
  NV,
  OFFEN,
  OFFSET,
  OFFSET0,
  OFFSET1,
  OMOD,
  OP,
  OP_SEL,
  OP_SEL_HI,
  ROW_MASK,
  S0,
  S1,
  SADDR,
  SBASE,
  SC0,
  SC1,
  SD,
  SDATA,
  SDST,
  SEG,
  SIMM16,
  SOFFSET,
  SOFFSET_EN,
  SRC0,
  SRC0_ABS,
  SRC0_NEG,
  SRC0_SEL,
  SRC0_SEXT,
  SRC1,
  SRC1_ABS,
  SRC1_NEG,
  SRC1_SEL,
  SRC1_SEXT,
  SRC2,
  SRSRC,
  SSRC0,
  SSRC1,
  SVE,
  VADDR,
  VDATA,
  VDST,
  VSRC0,
  VSRC1,
  NUM_FIELDS,
  NO_FIELD = 0xff  // implicit operand, not encoded
};

// Bits [valueLo, valueLo+width) of the field value go to instruction bits
// [loBit, loBit+width). A field split over several ranges has one entry per
// range. padBits > 0 means the value's low padBits bits are implied (equal to
// padValue) and are not stored, e.g. SBASE takes the SGPR number of an
// aligned pair and stores it shifted right by one.
struct FieldSpec {
  Field field;
  uint8_t loBit;
  uint8_t width;
  uint8_t valueLo;
  uint8_t padBits;
  uint8_t padValue;
};

// fixedBits/fixedMask cover instruction bits 63:0: the format's ENCODING field
// and any other identifier bits outside the opcode field (e.g. SEG of the
// FLAT variants). Fields wholly inside fixedMask are not listed in `fields`.
struct FormatSpec {
  const char *name;
  uint8_t bits;
  Field opField;
  uint64_t fixedBits;
  uint64_t fixedMask;
  const FieldSpec *fields;
  uint8_t nfields;
};

static constexpr FieldSpec fields_ENC_SOP1[] = {
  {OP, 8, 8, 0, 0, 0},
  {SDST, 16, 7, 0, 0, 0},
  {SSRC0, 0, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_ENC_SOPC[] = {
  {OP, 16, 7, 0, 0, 0},
  {SSRC0, 0, 8, 0, 0, 0},
  {SSRC1, 8, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_ENC_SOPP[] = {
  {OP, 16, 7, 0, 0, 0},
  {SIMM16, 0, 16, 0, 0, 0},
};
static constexpr FieldSpec fields_ENC_SOPK[] = {
  {OP, 23, 5, 0, 0, 0},
  {SDST, 16, 7, 0, 0, 0},
  {SIMM16, 0, 16, 0, 0, 0},
};
static constexpr FieldSpec fields_ENC_SOP2[] = {
  {OP, 23, 7, 0, 0, 0},
  {SDST, 16, 7, 0, 0, 0},
  {SSRC0, 0, 8, 0, 0, 0},
  {SSRC1, 8, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_ENC_SMEM[] = {
  {GLC, 16, 1, 0, 0, 0},
  {IMM, 17, 1, 0, 0, 0},
  {NV, 15, 1, 0, 0, 0},
  {OFFSET, 32, 21, 0, 0, 0},
  {OP, 18, 8, 0, 0, 0},
  {SBASE, 0, 6, 1, 1, 0},
  {SDATA, 6, 7, 0, 0, 0},
  {SOFFSET, 57, 7, 0, 0, 0},
  {SOFFSET_EN, 14, 1, 0, 0, 0},
};
static constexpr FieldSpec fields_ENC_VOP1[] = {
  {OP, 9, 8, 0, 0, 0},
  {SRC0, 0, 9, 0, 0, 0},
  {VDST, 17, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_ENC_VOPC[] = {
  {OP, 17, 8, 0, 0, 0},
  {SRC0, 0, 9, 0, 0, 0},
  {VSRC1, 9, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_ENC_VOP2[] = {
  {OP, 25, 6, 0, 0, 0},
  {SRC0, 0, 9, 0, 0, 0},
  {VDST, 17, 8, 0, 0, 0},
  {VSRC1, 9, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_ENC_VOP3P[] = {
  {CLAMP, 15, 1, 0, 0, 0},
  {NEG, 61, 3, 0, 0, 0},
  {NEG_HI, 8, 3, 0, 0, 0},
  {OP, 16, 7, 0, 0, 0},
  {OP_SEL, 11, 3, 0, 0, 0},
  {OP_SEL_HI, 59, 2, 0, 0, 0},
  {OP_SEL_HI, 14, 1, 2, 0, 0},
  {SRC0, 32, 9, 0, 0, 0},
  {SRC1, 41, 9, 0, 0, 0},
  {SRC2, 50, 9, 0, 0, 0},
  {VDST, 0, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_ENC_VOP3[] = {
  {ABS, 8, 3, 0, 0, 0},
  {CLAMP, 15, 1, 0, 0, 0},
  {NEG, 61, 3, 0, 0, 0},
  {OMOD, 59, 2, 0, 0, 0},
  {OP, 16, 10, 0, 0, 0},
  {OP_SEL, 11, 4, 0, 0, 0},
  {SRC0, 32, 9, 0, 0, 0},
  {SRC1, 41, 9, 0, 0, 0},
  {SRC2, 50, 9, 0, 0, 0},
  {VDST, 0, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_ENC_DS[] = {
  {ACC, 25, 1, 0, 0, 0},
  {ADDR, 32, 8, 0, 0, 0},
  {DATA0, 40, 8, 0, 0, 0},
  {DATA1, 48, 8, 0, 0, 0},
  {GDS, 16, 1, 0, 0, 0},
  {OFFSET0, 0, 8, 0, 0, 0},
  {OFFSET1, 8, 8, 0, 0, 0},
  {OP, 17, 8, 0, 0, 0},
  {VDST, 56, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_ENC_MUBUF[] = {
  {ACC, 55, 1, 0, 0, 0},
  {IDXEN, 13, 1, 0, 0, 0},
  {LDS, 16, 1, 0, 0, 0},
  {NT, 17, 1, 0, 0, 0},
  {OFFEN, 12, 1, 0, 0, 0},
  {OFFSET, 0, 12, 0, 0, 0},
  {OP, 18, 7, 0, 0, 0},
  {SC0, 14, 1, 0, 0, 0},
  {SC1, 15, 1, 0, 0, 0},
  {SOFFSET, 56, 8, 0, 0, 0},
  {SRSRC, 48, 5, 2, 2, 0},
  {VADDR, 32, 8, 0, 0, 0},
  {VDATA, 40, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_ENC_MTBUF[] = {
  {ACC, 55, 1, 0, 0, 0},
  {DFMT, 19, 4, 0, 0, 0},
  {IDXEN, 13, 1, 0, 0, 0},
  {NFMT, 23, 3, 0, 0, 0},
  {NT, 54, 1, 0, 0, 0},
  {OFFEN, 12, 1, 0, 0, 0},
  {OFFSET, 0, 12, 0, 0, 0},
  {OP, 15, 4, 0, 0, 0},
  {SC0, 14, 1, 0, 0, 0},
  {SC1, 53, 1, 0, 0, 0},
  {SOFFSET, 56, 8, 0, 0, 0},
  {SRSRC, 48, 5, 2, 2, 0},
  {VADDR, 32, 8, 0, 0, 0},
  {VDATA, 40, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_ENC_FLAT[] = {
  {ACC, 55, 1, 0, 0, 0},
  {ADDR, 32, 8, 0, 0, 0},
  {DATA, 40, 8, 0, 0, 0},
  {NT, 17, 1, 0, 0, 0},
  {OFFSET, 0, 12, 0, 0, 0},
  {OP, 18, 7, 0, 0, 0},
  {SADDR, 48, 7, 0, 0, 0},
  {SC0, 16, 1, 0, 0, 0},
  {SC1, 25, 1, 0, 0, 0},
  {SVE, 13, 1, 0, 0, 0},
  {VDST, 56, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_ENC_FLAT_GLBL[] = {
  {ACC, 55, 1, 0, 0, 0},
  {ADDR, 32, 8, 0, 0, 0},
  {DATA, 40, 8, 0, 0, 0},
  {NT, 17, 1, 0, 0, 0},
  {OFFSET, 0, 13, 0, 0, 0},
  {OP, 18, 7, 0, 0, 0},
  {SADDR, 48, 7, 0, 0, 0},
  {SC0, 16, 1, 0, 0, 0},
  {SC1, 25, 1, 0, 0, 0},
  {SVE, 13, 1, 0, 0, 0},
  {VDST, 56, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_ENC_FLAT_SCRATCH[] = {
  {ACC, 55, 1, 0, 0, 0},
  {ADDR, 32, 8, 0, 0, 0},
  {DATA, 40, 8, 0, 0, 0},
  {NT, 17, 1, 0, 0, 0},
  {OFFSET, 0, 13, 0, 0, 0},
  {OP, 18, 7, 0, 0, 0},
  {SADDR, 48, 7, 0, 0, 0},
  {SC0, 16, 1, 0, 0, 0},
  {SC1, 25, 1, 0, 0, 0},
  {SVE, 13, 1, 0, 0, 0},
  {VDST, 56, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_SOP1_INST_LITERAL[] = {
  {LITERAL, 32, 32, 0, 0, 0},
  {OP, 8, 8, 0, 0, 0},
  {SDST, 16, 7, 0, 0, 0},
  {SSRC0, 0, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_SOP2_INST_LITERAL[] = {
  {LITERAL, 32, 32, 0, 0, 0},
  {OP, 23, 7, 0, 0, 0},
  {SDST, 16, 7, 0, 0, 0},
  {SSRC0, 0, 8, 0, 0, 0},
  {SSRC1, 8, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_SOPC_INST_LITERAL[] = {
  {LITERAL, 32, 32, 0, 0, 0},
  {OP, 16, 7, 0, 0, 0},
  {SSRC0, 0, 8, 0, 0, 0},
  {SSRC1, 8, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_SOPK_INST_LITERAL[] = {
  {LITERAL, 32, 32, 0, 0, 0},
  {OP, 23, 5, 0, 0, 0},
  {SDST, 16, 7, 0, 0, 0},
  {SIMM16, 0, 16, 0, 0, 0},
};
static constexpr FieldSpec fields_VOP1_INST_LITERAL[] = {
  {LITERAL, 32, 32, 0, 0, 0},
  {OP, 9, 8, 0, 0, 0},
  {SRC0, 0, 9, 0, 0, 0},
  {VDST, 17, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_VOP1_VOP_DPP[] = {
  {BANK_MASK, 56, 4, 0, 0, 0},
  {BOUND_CTRL, 51, 1, 0, 0, 0},
  {DPP_CTRL, 40, 9, 0, 0, 0},
  {OP, 9, 8, 0, 0, 0},
  {ROW_MASK, 60, 4, 0, 0, 0},
  {SRC0, 0, 9, 0, 0, 0},
  {SRC0_ABS, 53, 1, 0, 0, 0},
  {SRC0_NEG, 52, 1, 0, 0, 0},
  {SRC1_ABS, 55, 1, 0, 0, 0},
  {SRC1_NEG, 54, 1, 0, 0, 0},
  {VDST, 17, 8, 0, 0, 0},
  {VSRC0, 32, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_VOP1_VOP_SDWA[] = {
  {CLAMP, 45, 1, 0, 0, 0},
  {DST_SEL, 40, 3, 0, 0, 0},
  {DST_UNUSED, 43, 2, 0, 0, 0},
  {OMOD, 46, 2, 0, 0, 0},
  {OP, 9, 8, 0, 0, 0},
  {S0, 55, 1, 0, 0, 0},
  {S1, 63, 1, 0, 0, 0},
  {SRC0, 0, 9, 0, 0, 0},
  {SRC0_ABS, 53, 1, 0, 0, 0},
  {SRC0_NEG, 52, 1, 0, 0, 0},
  {SRC0_SEL, 48, 3, 0, 0, 0},
  {SRC0_SEXT, 51, 1, 0, 0, 0},
  {SRC1_ABS, 61, 1, 0, 0, 0},
  {SRC1_NEG, 60, 1, 0, 0, 0},
  {SRC1_SEL, 56, 3, 0, 0, 0},
  {SRC1_SEXT, 59, 1, 0, 0, 0},
  {VDST, 17, 8, 0, 0, 0},
  {VSRC0, 32, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_VOP2_INST_LITERAL[] = {
  {LITERAL, 32, 32, 0, 0, 0},
  {OP, 25, 6, 0, 0, 0},
  {SRC0, 0, 9, 0, 0, 0},
  {VDST, 17, 8, 0, 0, 0},
  {VSRC1, 9, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_VOP2_VOP_DPP[] = {
  {BANK_MASK, 56, 4, 0, 0, 0},
  {BOUND_CTRL, 51, 1, 0, 0, 0},
  {DPP_CTRL, 40, 9, 0, 0, 0},
  {OP, 25, 6, 0, 0, 0},
  {ROW_MASK, 60, 4, 0, 0, 0},
  {SRC0, 0, 9, 0, 0, 0},
  {SRC0_ABS, 53, 1, 0, 0, 0},
  {SRC0_NEG, 52, 1, 0, 0, 0},
  {SRC1_ABS, 55, 1, 0, 0, 0},
  {SRC1_NEG, 54, 1, 0, 0, 0},
  {VDST, 17, 8, 0, 0, 0},
  {VSRC0, 32, 8, 0, 0, 0},
  {VSRC1, 9, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_VOP2_VOP_SDWA[] = {
  {CLAMP, 45, 1, 0, 0, 0},
  {DST_SEL, 40, 3, 0, 0, 0},
  {DST_UNUSED, 43, 2, 0, 0, 0},
  {OMOD, 46, 2, 0, 0, 0},
  {OP, 25, 6, 0, 0, 0},
  {S0, 55, 1, 0, 0, 0},
  {S1, 63, 1, 0, 0, 0},
  {SRC0, 0, 9, 0, 0, 0},
  {SRC0_ABS, 53, 1, 0, 0, 0},
  {SRC0_NEG, 52, 1, 0, 0, 0},
  {SRC0_SEL, 48, 3, 0, 0, 0},
  {SRC0_SEXT, 51, 1, 0, 0, 0},
  {SRC1_ABS, 61, 1, 0, 0, 0},
  {SRC1_NEG, 60, 1, 0, 0, 0},
  {SRC1_SEL, 56, 3, 0, 0, 0},
  {SRC1_SEXT, 59, 1, 0, 0, 0},
  {VDST, 17, 8, 0, 0, 0},
  {VSRC0, 32, 8, 0, 0, 0},
  {VSRC1, 9, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_VOP2_VOP_SDWA_SDST_ENC[] = {
  {OP, 25, 6, 0, 0, 0},
  {S0, 55, 1, 0, 0, 0},
  {S1, 63, 1, 0, 0, 0},
  {SD, 47, 1, 0, 0, 0},
  {SDST, 40, 7, 0, 0, 0},
  {SRC0, 0, 9, 0, 0, 0},
  {SRC0_ABS, 53, 1, 0, 0, 0},
  {SRC0_NEG, 52, 1, 0, 0, 0},
  {SRC0_SEL, 48, 3, 0, 0, 0},
  {SRC0_SEXT, 51, 1, 0, 0, 0},
  {SRC1_ABS, 61, 1, 0, 0, 0},
  {SRC1_NEG, 60, 1, 0, 0, 0},
  {SRC1_SEL, 56, 3, 0, 0, 0},
  {SRC1_SEXT, 59, 1, 0, 0, 0},
  {VDST, 17, 8, 0, 0, 0},
  {VSRC0, 32, 8, 0, 0, 0},
  {VSRC1, 9, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_VOP3_SDST_ENC[] = {
  {CLAMP, 15, 1, 0, 0, 0},
  {NEG, 61, 3, 0, 0, 0},
  {OMOD, 59, 2, 0, 0, 0},
  {OP, 16, 10, 0, 0, 0},
  {SDST, 8, 7, 0, 0, 0},
  {SRC0, 32, 9, 0, 0, 0},
  {SRC1, 41, 9, 0, 0, 0},
  {SRC2, 50, 9, 0, 0, 0},
  {VDST, 0, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_VOP3P_MFMA[] = {
  {ABID, 11, 4, 0, 0, 0},
  {ACC, 59, 2, 0, 0, 0},
  {ACC_CD, 15, 1, 0, 0, 0},
  {BLGP, 61, 3, 0, 0, 0},
  {CBSZ, 8, 3, 0, 0, 0},
  {OP, 16, 7, 0, 0, 0},
  {SRC0, 32, 9, 0, 0, 0},
  {SRC1, 41, 9, 0, 0, 0},
  {SRC2, 50, 9, 0, 0, 0},
  {VDST, 0, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_VOPC_INST_LITERAL[] = {
  {LITERAL, 32, 32, 0, 0, 0},
  {OP, 17, 8, 0, 0, 0},
  {SRC0, 0, 9, 0, 0, 0},
  {VSRC1, 9, 8, 0, 0, 0},
};
static constexpr FieldSpec fields_VOPC_VOP_SDWA_SDST_ENC[] = {
  {OP, 17, 8, 0, 0, 0},
  {S0, 55, 1, 0, 0, 0},
  {S1, 63, 1, 0, 0, 0},
  {SD, 47, 1, 0, 0, 0},
  {SDST, 40, 7, 0, 0, 0},
  {SRC0, 0, 9, 0, 0, 0},
  {SRC0_ABS, 53, 1, 0, 0, 0},
  {SRC0_NEG, 52, 1, 0, 0, 0},
  {SRC0_SEL, 48, 3, 0, 0, 0},
  {SRC0_SEXT, 51, 1, 0, 0, 0},
  {SRC1_ABS, 61, 1, 0, 0, 0},
  {SRC1_NEG, 60, 1, 0, 0, 0},
  {SRC1_SEL, 56, 3, 0, 0, 0},
  {SRC1_SEXT, 59, 1, 0, 0, 0},
  {VSRC0, 32, 8, 0, 0, 0},
  {VSRC1, 9, 8, 0, 0, 0},
};

static constexpr FormatSpec formats[NUM_FORMATS] = {
  {"ENC_SOP1", 32, OP, 0xbe800000ull, 0xff800000ull, fields_ENC_SOP1, sizeof(fields_ENC_SOP1) / sizeof(FieldSpec)},
  {"ENC_SOPC", 32, OP, 0xbf000000ull, 0xff800000ull, fields_ENC_SOPC, sizeof(fields_ENC_SOPC) / sizeof(FieldSpec)},
  {"ENC_SOPP", 32, OP, 0xbf800000ull, 0xff800000ull, fields_ENC_SOPP, sizeof(fields_ENC_SOPP) / sizeof(FieldSpec)},
  {"ENC_SOPK", 32, OP, 0xb0000000ull, 0xf0000000ull, fields_ENC_SOPK, sizeof(fields_ENC_SOPK) / sizeof(FieldSpec)},
  {"ENC_SOP2", 32, OP, 0x80000000ull, 0xc0000000ull, fields_ENC_SOP2, sizeof(fields_ENC_SOP2) / sizeof(FieldSpec)},
  {"ENC_SMEM", 64, OP, 0xc0000000ull, 0xfc000000ull, fields_ENC_SMEM, sizeof(fields_ENC_SMEM) / sizeof(FieldSpec)},
  {"ENC_VOP1", 32, OP, 0x7e000000ull, 0xfe000000ull, fields_ENC_VOP1, sizeof(fields_ENC_VOP1) / sizeof(FieldSpec)},
  {"ENC_VOPC", 32, OP, 0x7c000000ull, 0xfe000000ull, fields_ENC_VOPC, sizeof(fields_ENC_VOPC) / sizeof(FieldSpec)},
  {"ENC_VOP2", 32, OP, 0x0ull, 0x80000000ull, fields_ENC_VOP2, sizeof(fields_ENC_VOP2) / sizeof(FieldSpec)},
  {"ENC_VOP3P", 64, OP, 0xd3800000ull, 0xff800000ull, fields_ENC_VOP3P, sizeof(fields_ENC_VOP3P) / sizeof(FieldSpec)},
  {"ENC_VOP3", 64, OP, 0xd0000000ull, 0xfc000000ull, fields_ENC_VOP3, sizeof(fields_ENC_VOP3) / sizeof(FieldSpec)},
  {"ENC_DS", 64, OP, 0xd8000000ull, 0xfc000000ull, fields_ENC_DS, sizeof(fields_ENC_DS) / sizeof(FieldSpec)},
  {"ENC_MUBUF", 64, OP, 0xe0000000ull, 0xfc000000ull, fields_ENC_MUBUF, sizeof(fields_ENC_MUBUF) / sizeof(FieldSpec)},
  {"ENC_MTBUF", 64, OP, 0xe8000000ull, 0xfc000000ull, fields_ENC_MTBUF, sizeof(fields_ENC_MTBUF) / sizeof(FieldSpec)},
  {"ENC_FLAT", 64, OP, 0xdc000000ull, 0xfc00c000ull, fields_ENC_FLAT, sizeof(fields_ENC_FLAT) / sizeof(FieldSpec)},
  {"ENC_FLAT_GLBL", 64, OP, 0xdc008000ull, 0xfc00c000ull, fields_ENC_FLAT_GLBL, sizeof(fields_ENC_FLAT_GLBL) / sizeof(FieldSpec)},
  {"ENC_FLAT_SCRATCH", 64, OP, 0xdc004000ull, 0xfc00c000ull, fields_ENC_FLAT_SCRATCH, sizeof(fields_ENC_FLAT_SCRATCH) / sizeof(FieldSpec)},
  {"SOP1_INST_LITERAL", 64, OP, 0xbe800000ull, 0xff800000ull, fields_SOP1_INST_LITERAL, sizeof(fields_SOP1_INST_LITERAL) / sizeof(FieldSpec)},
  {"SOP2_INST_LITERAL", 64, OP, 0x80000000ull, 0xc0000000ull, fields_SOP2_INST_LITERAL, sizeof(fields_SOP2_INST_LITERAL) / sizeof(FieldSpec)},
  {"SOPC_INST_LITERAL", 64, OP, 0xbf000000ull, 0xff800000ull, fields_SOPC_INST_LITERAL, sizeof(fields_SOPC_INST_LITERAL) / sizeof(FieldSpec)},
  {"SOPK_INST_LITERAL", 64, OP, 0xb0000000ull, 0xf0000000ull, fields_SOPK_INST_LITERAL, sizeof(fields_SOPK_INST_LITERAL) / sizeof(FieldSpec)},
  {"VOP1_INST_LITERAL", 64, OP, 0x7e000000ull, 0xfe000000ull, fields_VOP1_INST_LITERAL, sizeof(fields_VOP1_INST_LITERAL) / sizeof(FieldSpec)},
  {"VOP1_VOP_DPP", 64, OP, 0x7e000000ull, 0xfe000000ull, fields_VOP1_VOP_DPP, sizeof(fields_VOP1_VOP_DPP) / sizeof(FieldSpec)},
  {"VOP1_VOP_SDWA", 64, OP, 0x7e000000ull, 0xfe000000ull, fields_VOP1_VOP_SDWA, sizeof(fields_VOP1_VOP_SDWA) / sizeof(FieldSpec)},
  {"VOP2_INST_LITERAL", 64, OP, 0x0ull, 0x80000000ull, fields_VOP2_INST_LITERAL, sizeof(fields_VOP2_INST_LITERAL) / sizeof(FieldSpec)},
  {"VOP2_VOP_DPP", 64, OP, 0x0ull, 0x80000000ull, fields_VOP2_VOP_DPP, sizeof(fields_VOP2_VOP_DPP) / sizeof(FieldSpec)},
  {"VOP2_VOP_SDWA", 64, OP, 0x0ull, 0x80000000ull, fields_VOP2_VOP_SDWA, sizeof(fields_VOP2_VOP_SDWA) / sizeof(FieldSpec)},
  {"VOP2_VOP_SDWA_SDST_ENC", 64, OP, 0x0ull, 0x80000000ull, fields_VOP2_VOP_SDWA_SDST_ENC, sizeof(fields_VOP2_VOP_SDWA_SDST_ENC) / sizeof(FieldSpec)},
  {"VOP3_SDST_ENC", 64, OP, 0xd0000000ull, 0xfc000000ull, fields_VOP3_SDST_ENC, sizeof(fields_VOP3_SDST_ENC) / sizeof(FieldSpec)},
  {"VOP3P_MFMA", 64, OP, 0xd3800000ull, 0xff800000ull, fields_VOP3P_MFMA, sizeof(fields_VOP3P_MFMA) / sizeof(FieldSpec)},
  {"VOPC_INST_LITERAL", 64, OP, 0x7c000000ull, 0xfe000000ull, fields_VOPC_INST_LITERAL, sizeof(fields_VOPC_INST_LITERAL) / sizeof(FieldSpec)},
  {"VOPC_VOP_SDWA_SDST_ENC", 64, OP, 0x7c000000ull, 0xfe000000ull, fields_VOPC_VOP_SDWA_SDST_ENC, sizeof(fields_VOPC_VOP_SDWA_SDST_ENC) / sizeof(FieldSpec)},
};

struct NamedReg {
  const char *name;
  uint16_t code;
};

static constexpr NamedReg specialRegs[] = {
  {"flat_scratch_lo", 102},
  {"flat_scratch_hi", 103},
  {"xnack_mask_lo", 104},
  {"xnack_mask_hi", 105},
  {"vcc_lo", 106},
  {"vcc_hi", 107},
  {"ttmp0", 108},
  {"ttmp1", 109},
  {"ttmp2", 110},
  {"ttmp3", 111},
  {"ttmp4", 112},
  {"ttmp5", 113},
  {"ttmp6", 114},
  {"ttmp7", 115},
  {"ttmp8", 116},
  {"ttmp9", 117},
  {"ttmp10", 118},
  {"ttmp11", 119},
  {"ttmp12", 120},
  {"ttmp13", 121},
  {"ttmp14", 122},
  {"ttmp15", 123},
  {"m0", 124},
  {"exec_lo", 126},
  {"exec_hi", 127},
};

}  // namespace detail
}}  // namespace Dyninst::amdgpu_gfx950

#endif  // AMDGPU_GFX950_ENCODING_H
