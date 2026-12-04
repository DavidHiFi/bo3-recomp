// Xenos microcode -> GLSL translator.
//
// Instruction encodings come from Xenia's ucode.h (vendored); semantics follow Xenia's
// shader translators and XenosRecomp. Structure of the generated code:
//
//   void xmain() { int pc = 0; while (true) { switch (pc) { case 0: ... case N: ... } return; } }
//
// Each control-flow instruction is one case; jumps set pc and `continue`, the end of the
// shader returns. main() initialises registers (vertex index / interpolants), calls xmain(),
// then writes the outputs (position transform to host NDC, colours, depth).
#include "shader_translator.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstdarg>
#include <cstring>
#include <map>

#include "xenia/gpu/ucode.h"

bool CompileGlslStage(int stageIndex, const std::string& glsl, std::vector<uint32_t>& spirv, std::string& error);   // (shader_compiler.cpp)
using namespace xe::gpu;
using namespace xe::gpu::ucode;

namespace
{
const char kSwz[] = "xyzw";

std::string Fmt(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
std::string Fmt(const char* fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return buf;
}

static uint32_t s_texSlotsK[3] = { 32, 32, 32 };   // 2D / 3D / cube
static uint32_t s_texSlots = 32;   // (ShaderTranslatorSetTexSlots)
static bool s_vsStores = true, s_psStores = true;   // vertex / fragment shaders may write storage buffers (memexport)

struct Translator
{
    bool ps;
    const uint32_t* code;
    uint32_t dwords;
    std::string out;
    TranslatedShader result;
    // Vertex fetch specialised per format: every fetch of a shader names its format, sign and normalisation as constants, so instead of calling the
    // generic vfetch() (a switch over fifteen formats and its unpacking helpers, which each driver has to inline and fold for every fetch - slow on
    // Metal / Mali) the shader gets one small function per (format, signed, normalised, no-zero) with only that case in it.
    std::map<std::string, int> vfIds;
    std::string vfSpec;
    static std::string VfComp(const std::string& w, int off, int width, bool sgn, bool norm, bool noZero)
    {
        if (sgn)
        {
            std::string iv = Fmt("float(bitfieldExtract(int(%s), %d, %d))", w.c_str(), off, width);
            if (!norm) return iv;
            const double sc = double((1u << (width - 1)) - 1u) + (noZero ? 0.5 : 0.0);
            return noZero ? Fmt("((%s + 0.5) / %.9g)", iv.c_str(), sc) : Fmt("max(%s / %.9g, -1.0)", iv.c_str(), sc);
        }
        std::string uv = Fmt("float(bitfieldExtract(%s, %d, %d))", w.c_str(), off, width);
        return norm ? Fmt("(%s / %.9g)", uv.c_str(), double((1ull << width) - 1)) : uv;
    }
    std::string VfetchFn(uint32_t fmt, bool sgn, bool norm, bool noZero)
    {
        const std::string key = Fmt("%u/%d/%d/%d", fmt, int(sgn), int(norm), int(noZero));
        auto it = vfIds.find(key);
        if (it != vfIds.end()) return Fmt("vfSP%d", it->second);
        const int id = int(vfIds.size());
        vfIds[key] = id;
        auto C = [&](const char* w, int off, int width) { return VfComp(w, off, width, sgn, norm, noZero); };
        auto F = [&](const char* w) { return std::string("uintBitsToFloat(") + w + ")"; };
        int words = 1;
        std::string v = "vec4(0.0, 0.0, 0.0, 1.0)", post;
        switch (fmt)
        {
        case 6:  v = "vec4(" + C("w0", 0, 8) + ", " + C("w0", 8, 8) + ", " + C("w0", 16, 8) + ", " + C("w0", 24, 8) + ")"; break;
        case 7:  v = "vec4(" + C("w0", 0, 10) + ", " + C("w0", 10, 10) + ", " + C("w0", 20, 10) + ", " + C("w0", 30, 2) + ")"; break;
        case 16: v = "vec4(" + C("w0", 0, 11) + ", " + C("w0", 11, 11) + ", " + C("w0", 22, 10) + ", 1.0)"; break;
        case 17: v = "vec4(" + C("w0", 0, 10) + ", " + C("w0", 10, 11) + ", " + C("w0", 21, 11) + ", 1.0)"; break;
        case 25: v = "vec4(" + C("w0", 0, 16) + ", " + C("w0", 16, 16) + ", 0.0, 1.0)"; break;
        case 26: words = 2; v = "vec4(" + C("w0", 0, 16) + ", " + C("w0", 16, 16) + ", " + C("w1", 0, 16) + ", " + C("w1", 16, 16) + ")"; break;
        case 31: v = "vec4(unpackHalf2x16(w0), 0.0, 1.0)"; break;
        case 32: words = 2; v = "vec4(unpackHalf2x16(w0), unpackHalf2x16(w1))"; break;
        case 33: v = sgn ? "vec4(float(int(w0)), 0.0, 0.0, 1.0)" : "vec4(float(w0), 0.0, 0.0, 1.0)"; break;
        case 34: words = 2; v = sgn ? "vec4(float(int(w0)), float(int(w1)), 0.0, 1.0)" : "vec4(float(w0), float(w1), 0.0, 1.0)"; break;
        case 35: words = 4; v = sgn ? "vec4(ivec4(uvec4(w0, w1, w2, w3)))" : "vec4(uvec4(w0, w1, w2, w3))"; break;
        case 36: v = "vec4(" + F("w0") + ", 0.0, 0.0, 1.0)"; break;
        case 37: words = 2; v = "vec4(" + F("w0") + ", " + F("w1") + ", 0.0, 1.0)"; break;
        case 38: words = 4; v = "vec4(" + F("w0") + ", " + F("w1") + ", " + F("w2") + ", " + F("w3") + ")"; break;
        case 57: words = 3; v = "vec4(" + F("w0") + ", " + F("w1") + ", " + F("w2") + ", 1.0)"; break;
        default: break;
        }
        if ((fmt == 33 || fmt == 34 || fmt == 35) && norm) post = sgn ? "    v *= 1.0 / 2147483647.0;\n" : "    v *= 1.0 / 4294967295.0;\n";
        std::string f = Fmt("vec4 vfSP%d(uint fc, int index, uint stride, int offset, float expScale) {\n", id);
        f += "    uint d0 = fetchDword(fc * 2u), d1 = fetchDword(fc * 2u + 1u);\n    uint base = d0 >> 2;\n    uint e = d1 & 3u;\n"
             "    uint a = base + uint(index) * stride + uint(offset);\n";
        for (int i = 0; i < words; i++)
            f += i == 0 ? "    uint w0 = swapE(MEMR((a) & 0x7FFFFFFu), e);\n" : Fmt("    uint w%d = swapE(MEMR((a + %du) & 0x7FFFFFFu), e);\n", i, i);
        f += "    vec4 v = " + v + ";\n" + post + "    return v * expScale;\n}\n";
        vfSpec += f;
        return Fmt("vfSP%d", id);
    }
    // last full vertex fetch (for mini fetches)
    uint32_t lastVfetchConst = 0, lastVfetchSrc = 0, lastVfetchSrcSwz = 0, lastVfetchStride = 0;
    bool lastVfetchRounded = false;

    void L(const std::string& s) { out += "        "; out += s; out += '\n'; }
    // A line only needed when some instruction reads the previous scalar result (ps): marked with \x01, kept or dropped at the end (RemovePsLines)
    bool psRead = false;
    void LPs(const std::string& s) { out += "        \x01"; out += s; out += '\n'; }

    // ---------------------------------------------------------------- operands

    // Registers used: the array is sized to them, and only relative addressing needs the full
    // dynamically indexed file (which drivers keep in scratch memory - very slow).
    mutable uint32_t maxTemp = 0;
    mutable bool relativeTemps = false;

    std::string TempReg(uint32_t reg, bool relative) const
    {
        if (relative) { relativeTemps = true; return Fmt("r[clamp(%u + aL, 0, 63)]", reg); }
        maxTemp = std::max(maxTemp, reg);
        return Fmt("r[%u]", reg);
    }

    mutable uint64_t constChunks = 0;   // groups of 4 float constants read
    uint64_t fetchVec4 = 0;             // uvec4s of fetchc[] read (bit i = fetch dwords 4i..4i+3)
    void NoteFetchDwords(uint32_t first, uint32_t count)
    {
        for (uint32_t d = first; d < first + count && d < 192; d++) fetchVec4 |= 1ull << (d >> 2);
    }
    mutable bool relativeConsts = false;

    std::string ConstReg(uint32_t reg, bool addressed, bool a0Relative) const
    {
        if (!addressed) { constChunks |= 1ull << ((reg >> 2) & 63); return Fmt("cc(%uu)", reg); }
        relativeConsts = true;
        return Fmt("cc(uint(clamp(int(%u) + %s, 0, 255)))", reg, a0Relative ? "a0" : "aL");
    }

    // memexport: the constants an eA write reads hold the stream (base address, count, format).
    void NoteStreamConstants(const AluInstruction& in)
    {
        for (uint32_t i = 1; i <= 3; i++)
        {
            if (in.src_is_temp(i) || in.src_const_is_addressed(i)) continue;
            uint8_t reg = uint8_t(in.src_reg(i));
            bool known = false;
            for (uint32_t k = 0; k < result.memexportConstCount; k++) known |= result.memexportConsts[k] == reg;
            if (!known && result.memexportConstCount < 4) result.memexportConsts[result.memexportConstCount++] = reg;
        }
    }

    // Full 4-component vector operand of source i (1..3).
    std::string VecOperand(const AluInstruction& in, uint32_t i)
    {
        uint32_t reg = in.src_reg(i);
        std::string base;
        bool abs;
        if (in.src_is_temp(i))
        {
            base = TempReg(AluInstruction::src_temp_reg(reg), AluInstruction::is_src_temp_relative(reg));
            abs = AluInstruction::is_src_temp_value_absolute(reg);
        }
        else
        {
            base = ConstReg(reg, in.src_const_is_addressed(i), in.is_const_address_register_relative());
            abs = in.abs_constants();
        }
        uint32_t swz = in.src_swizzle(i);
        std::string s = base + ".";
        for (uint32_t c = 0; c < 4; c++) s += kSwz[AluInstruction::GetSwizzledComponentIndex(swz, c)];
        if (abs) s = "abs(" + s + ")";
        if (in.src_negate(i)) s = "(-" + s + ")";
        return s;
    }

    // Scalar operand from src3: which = 0 -> component 3 of the swizzle ("a"), 1 -> component 0 ("b").
    std::string ScalarOperand(const AluInstruction& in, uint32_t which)
    {
        uint32_t reg = in.src_reg(3);
        std::string base;
        bool abs;
        if (in.src_is_temp(3))
        {
            base = TempReg(AluInstruction::src_temp_reg(reg), AluInstruction::is_src_temp_relative(reg));
            abs = AluInstruction::is_src_temp_value_absolute(reg);
        }
        else
        {
            base = ConstReg(reg, in.src_const_is_addressed(3), in.is_const_address_register_relative());
            abs = in.abs_constants();
        }
        uint32_t swz = in.src_swizzle(3);
        uint32_t comp = which == 0 ? AluInstruction::GetSwizzledComponentIndex(swz, 3) : AluInstruction::GetSwizzledComponentIndex(swz, 0);
        std::string s = base + "." + kSwz[comp];
        if (abs) s = "abs(" + s + ")";
        if (in.src_negate(3)) s = "(-" + s + ")";
        return s;
    }

    // MULSC/ADDSC/SUBSC: constant operand (src3 as constant) and a temp register encoded
    // in the remaining bits.
    std::string ScalarConstOperand(const AluInstruction& in)
    {
        uint32_t swz = in.src_swizzle(3);
        std::string s = ConstReg(in.src_reg(3), in.src_const_is_addressed(3), in.is_const_address_register_relative()) +
                        "." + kSwz[AluInstruction::GetSwizzledComponentIndex(swz, 3)];
        if (in.abs_constants()) s = "abs(" + s + ")";
        if (in.src_negate(3)) s = "(-" + s + ")";
        return s;
    }
    std::string ScalarTempOperand(const AluInstruction& in)
    {
        uint32_t swz = in.src_swizzle(3);
        std::string s = TempReg(in.scalar_const_reg_op_src_temp_reg(), false) + "." + kSwz[AluInstruction::GetSwizzledComponentIndex(swz, 0)];
        if (in.src_negate(3)) s = "(-" + s + ")";
        return s;
    }

    // ---------------------------------------------------------------- ALU

    void Alu(const AluInstruction& in)
    {
        if (in.is_predicated()) L(Fmt("if (%sp0) {", in.predicate_condition() ? "" : "!"));

        // Vector op (evaluated into vres before anything is written).
        auto A = [&] { return VecOperand(in, 1); };
        auto B = [&] { return VecOperand(in, 2); };
        auto C = [&] { return VecOperand(in, 3); };
        std::string v;
        bool vectorUsed = in.vector_write_mask() != 0 || in.is_export();
        switch (in.vector_opcode())
        {
        case AluVectorOpcode::kAdd: v = A() + " + " + B(); break;
        case AluVectorOpcode::kMul: v = "xmul(" + A() + ", " + B() + ")"; break;
        case AluVectorOpcode::kMax: { std::string a = A(), b = B(); v = a == b ? a : "max(" + a + ", " + b + ")"; break; }   // (max(x, x) is the Xenos MOV: just x)
        case AluVectorOpcode::kMin: v = "min(" + A() + ", " + B() + ")"; break;
        case AluVectorOpcode::kSeq: v = "vec4(equal(" + A() + ", " + B() + "))"; break;
        case AluVectorOpcode::kSgt: v = "vec4(greaterThan(" + A() + ", " + B() + "))"; break;
        case AluVectorOpcode::kSge: v = "vec4(greaterThanEqual(" + A() + ", " + B() + "))"; break;
        case AluVectorOpcode::kSne: v = "vec4(notEqual(" + A() + ", " + B() + "))"; break;
        case AluVectorOpcode::kFrc: v = "fract(" + A() + ")"; break;
        case AluVectorOpcode::kTrunc: v = "trunc(" + A() + ")"; break;
        case AluVectorOpcode::kFloor: v = "floor(" + A() + ")"; break;
        case AluVectorOpcode::kMad: v = "xmul(" + A() + ", " + B() + ") + " + C(); break;
        case AluVectorOpcode::kCndEq: v = "mix(" + C() + ", " + B() + ", equal(" + A() + ", vec4(0.0)))"; break;
        case AluVectorOpcode::kCndGe: v = "mix(" + C() + ", " + B() + ", greaterThanEqual(" + A() + ", vec4(0.0)))"; break;
        case AluVectorOpcode::kCndGt: v = "mix(" + C() + ", " + B() + ", greaterThan(" + A() + ", vec4(0.0)))"; break;
        case AluVectorOpcode::kDp4: v = "vec4(xdot4(" + A() + ", " + B() + "))"; break;
        case AluVectorOpcode::kDp3: v = "vec4(xdot4(vec4((" + A() + ").xyz, 0.0), vec4((" + B() + ").xyz, 0.0)))"; break;
        case AluVectorOpcode::kDp2Add: v = "vec4(xdot4(vec4((" + A() + ").xy, 0.0, 0.0), vec4((" + B() + ").xy, 0.0, 0.0)) + (" + C() + ").x)"; break;
        case AluVectorOpcode::kCube: v = "xcube(" + A() + ", " + B() + ")"; break;
        case AluVectorOpcode::kMax4: { std::string a = A(); v = "vec4(max(max((" + a + ").x, (" + a + ").y), max((" + a + ").z, (" + a + ").w)))"; break; }
        case AluVectorOpcode::kSetpEqPush:
        case AluVectorOpcode::kSetpNePush:
        case AluVectorOpcode::kSetpGtPush:
        case AluVectorOpcode::kSetpGePush:
        {
            const char* cmp = in.vector_opcode() == AluVectorOpcode::kSetpEqPush ? "==" :
                              in.vector_opcode() == AluVectorOpcode::kSetpNePush ? "!=" :
                              in.vector_opcode() == AluVectorOpcode::kSetpGtPush ? ">" : ">=";
            L("vA = " + A() + "; vB = " + B() + ";");
            L(Fmt("p0n = vA.w == 0.0 && vB.w %s 0.0;", cmp));
            v = Fmt("vec4((vA.x == 0.0 && vB.x %s 0.0) ? 0.0 : vA.x + 1.0)", cmp);
            break;
        }
        case AluVectorOpcode::kKillEq:
        case AluVectorOpcode::kKillGt:
        case AluVectorOpcode::kKillGe:
        case AluVectorOpcode::kKillNe:
        {
            const char* f = in.vector_opcode() == AluVectorOpcode::kKillEq ? "equal" :
                            in.vector_opcode() == AluVectorOpcode::kKillGt ? "greaterThan" :
                            in.vector_opcode() == AluVectorOpcode::kKillGe ? "greaterThanEqual" : "notEqual";
            L(Fmt("killv = any(%s(%s, %s));", f, A().c_str(), B().c_str()));
            v = "vec4(killv ? 1.0 : 0.0)";
            result.kills = true;
            vectorUsed = true;
            break;
        }
        case AluVectorOpcode::kDst:
        {
            L("vA = " + A() + "; vB = " + B() + ";");
            v = "vec4(1.0, xmul1(vA.y, vB.y), vA.z, vB.w)";
            break;
        }
        case AluVectorOpcode::kMaxA:
        {
            L("vA = " + A() + "; vB = " + B() + ";");
            L("a0n = int(clamp(floor(vA.w + 0.5), -256.0, 255.0));");
            v = "max(vA, vB)";
            break;
        }
        default: v = "vec4(0.0)"; break;
        }
        bool setsP0FromVector = in.vector_opcode() >= AluVectorOpcode::kSetpEqPush && in.vector_opcode() <= AluVectorOpcode::kSetpGePush;
        if (in.vector_clamp()) v = "clamp(" + v + ", 0.0, 1.0)";
        if (vectorUsed) L("vres = " + v + ";");

        // Scalar op.
        AluScalarOpcode sop = in.scalar_opcode();
        auto sa = [&] { return ScalarOperand(in, 0); };
        auto sb = [&] { return ScalarOperand(in, 1); };
        std::string s;
        bool setsP0FromScalar = false, scalarKill = false, setsA0FromScalar = false, usesPs = false;
        switch (sop)
        {
        case AluScalarOpcode::kAdds: s = sa() + " + " + sb(); break;
        case AluScalarOpcode::kAddsPrev: usesPs = true; s = sa() + " + ps"; break;
        case AluScalarOpcode::kMuls: s = "xmul1(" + sa() + ", " + sb() + ")"; break;
        case AluScalarOpcode::kMulsPrev: usesPs = true; s = "xmul1(" + sa() + ", ps)"; break;
        case AluScalarOpcode::kMulsPrev2:
            usesPs = true;
            L("sA = " + sa() + "; sB = " + sb() + ";");
            s = "(ps == -3.402823466e38 || isinf(ps) || isnan(ps) || isinf(sB) || isnan(sB) || sB <= 0.0) ? -3.402823466e38 : xmul1(sA, ps)";
            break;
        case AluScalarOpcode::kMaxs: { std::string a = sa(), b = sb(); s = a == b ? a : "max(" + a + ", " + b + ")"; break; }
        case AluScalarOpcode::kMins: s = "min(" + sa() + ", " + sb() + ")"; break;
        case AluScalarOpcode::kSeqs: s = "(" + sa() + " == 0.0) ? 1.0 : 0.0"; break;
        case AluScalarOpcode::kSgts: s = "(" + sa() + " > 0.0) ? 1.0 : 0.0"; break;
        case AluScalarOpcode::kSges: s = "(" + sa() + " >= 0.0) ? 1.0 : 0.0"; break;
        case AluScalarOpcode::kSnes: s = "(" + sa() + " != 0.0) ? 1.0 : 0.0"; break;
        case AluScalarOpcode::kFrcs: s = "fract(" + sa() + ")"; break;
        case AluScalarOpcode::kTruncs: s = "trunc(" + sa() + ")"; break;
        case AluScalarOpcode::kFloors: s = "floor(" + sa() + ")"; break;
        case AluScalarOpcode::kExp: s = "exp2(" + sa() + ")"; break;
        case AluScalarOpcode::kLogc: s = "xlogc(" + sa() + ")"; break;
        case AluScalarOpcode::kLog: s = "log2(" + sa() + ")"; break;
        case AluScalarOpcode::kRcpc: s = "xrcpc(" + sa() + ")"; break;
        case AluScalarOpcode::kRcpf: s = "xrcpf(" + sa() + ")"; break;
        case AluScalarOpcode::kRcp: s = "1.0 / " + sa(); break;
        case AluScalarOpcode::kRsqc: s = "xrsqc(" + sa() + ")"; break;
        case AluScalarOpcode::kRsqf: s = "xrsqf(" + sa() + ")"; break;
        case AluScalarOpcode::kRsq: s = "inversesqrt(" + sa() + ")"; break;
        case AluScalarOpcode::kMaxAs:
            L("sA = " + sa() + "; sB = " + sb() + ";");
            setsA0FromScalar = true;
            L("a0n = int(clamp(floor(sA + 0.5), -256.0, 255.0));");
            s = "max(sA, sB)";
            break;
        case AluScalarOpcode::kMaxAsf:
            L("sA = " + sa() + "; sB = " + sb() + ";");
            setsA0FromScalar = true;
            L("a0n = int(clamp(floor(sA), -256.0, 255.0));");
            s = "max(sA, sB)";
            break;
        case AluScalarOpcode::kSubs: s = sa() + " - " + sb(); break;
        case AluScalarOpcode::kSubsPrev: usesPs = true; s = sa() + " - ps"; break;
        case AluScalarOpcode::kSetpEq: L("sA = " + sa() + ";"); L("p0n = sA == 0.0;"); s = "p0n ? 0.0 : 1.0"; setsP0FromScalar = true; break;
        case AluScalarOpcode::kSetpNe: L("sA = " + sa() + ";"); L("p0n = sA != 0.0;"); s = "p0n ? 0.0 : 1.0"; setsP0FromScalar = true; break;
        case AluScalarOpcode::kSetpGt: L("sA = " + sa() + ";"); L("p0n = sA > 0.0;"); s = "p0n ? 0.0 : 1.0"; setsP0FromScalar = true; break;
        case AluScalarOpcode::kSetpGe: L("sA = " + sa() + ";"); L("p0n = sA >= 0.0;"); s = "p0n ? 0.0 : 1.0"; setsP0FromScalar = true; break;
        case AluScalarOpcode::kSetpInv: L("sA = " + sa() + ";"); L("p0n = sA == 1.0;"); s = "p0n ? 0.0 : (sA == 0.0 ? 1.0 : sA)"; setsP0FromScalar = true; break;
        case AluScalarOpcode::kSetpPop: L("sA = " + sa() + ";"); L("p0n = sA - 1.0 <= 0.0;"); s = "p0n ? 0.0 : sA - 1.0"; setsP0FromScalar = true; break;
        case AluScalarOpcode::kSetpClr: L("p0n = false;"); s = "3.402823466e38"; setsP0FromScalar = true; break;
        case AluScalarOpcode::kSetpRstr: L("sA = " + sa() + ";"); L("p0n = sA == 0.0;"); s = "p0n ? 0.0 : sA"; setsP0FromScalar = true; break;
        case AluScalarOpcode::kKillsEq: s = "(" + sa() + " == 0.0) ? 1.0 : 0.0"; scalarKill = true; break;
        case AluScalarOpcode::kKillsGt: s = "(" + sa() + " > 0.0) ? 1.0 : 0.0"; scalarKill = true; break;
        case AluScalarOpcode::kKillsGe: s = "(" + sa() + " >= 0.0) ? 1.0 : 0.0"; scalarKill = true; break;
        case AluScalarOpcode::kKillsNe: s = "(" + sa() + " != 0.0) ? 1.0 : 0.0"; scalarKill = true; break;
        case AluScalarOpcode::kKillsOne: s = "(" + sa() + " == 1.0) ? 1.0 : 0.0"; scalarKill = true; break;
        case AluScalarOpcode::kSqrt: s = "sqrt(" + sa() + ")"; break;
        case AluScalarOpcode::kMulsc0:
        case AluScalarOpcode::kMulsc1: s = "xmul1(" + ScalarConstOperand(in) + ", " + ScalarTempOperand(in) + ")"; break;
        case AluScalarOpcode::kAddsc0:
        case AluScalarOpcode::kAddsc1: s = ScalarConstOperand(in) + " + " + ScalarTempOperand(in); break;
        case AluScalarOpcode::kSubsc0:
        case AluScalarOpcode::kSubsc1: s = ScalarConstOperand(in) + " - " + ScalarTempOperand(in); break;
        case AluScalarOpcode::kSin: s = "sin(" + sa() + ")"; break;
        case AluScalarOpcode::kCos: s = "cos(" + sa() + ")"; break;
        case AluScalarOpcode::kRetainPrev: usesPs = true; s = "ps"; break;
        default: s = "0.0"; break;
        }
        if (in.scalar_clamp()) s = "clamp(" + s + ", 0.0, 1.0)";
        // (the scalar result is only used by the writes below, the kills and the next instruction's "previous scalar": without any of them the line is dead)
        const bool sresNeeded = in.GetScalarOpResultWriteMask() != 0 || scalarKill;
        if (sresNeeded) { L("sres = " + s + ";"); if (usesPs) psRead = true; }
        else LPs("sres = " + s + ";");

        // Commit: predicate / address register / previous scalar.
        if (setsP0FromVector || setsP0FromScalar) L("p0 = p0n;");
        if (in.vector_opcode() == AluVectorOpcode::kMaxA || setsA0FromScalar) L("a0 = a0n;");
        LPs("ps = sres;");

        // Writes.
        uint32_t vmask = in.GetVectorOpResultWriteMask(), smask = in.GetScalarOpResultWriteMask();
        uint32_t zeroMask = in.GetConstant0WriteMask(), oneMask = in.GetConstant1WriteMask();
        std::string dst;
        if (in.is_export())
        {
            uint32_t e = in.vector_dest();
            if (ps)
            {
                if (e <= 3) { dst = Fmt("oC[%u]", e); result.colorExports |= 1u << e; }
                else if (e == 61) { dst = "oDepth"; result.writesDepth = true; }
                else if (e == 32) { dst = "eA"; NoteStreamConstants(in); }
                else if (e >= 33 && e <= 37) { result.memexports++; dst = Fmt("eM[%u]", e - 33); }
                else dst = "dummy";
            }
            else
            {
                if (e <= 15) dst = Fmt("oInterp[%u]", e);
                else if (e == 62) dst = "oPos";
                else if (e == 63) dst = "oPointSize";
                else if (e == 32) { dst = "eA"; NoteStreamConstants(in); }
                else if (e >= 33 && e <= 37) { result.memexports++; dst = Fmt("eM[%u]", e - 33); }
                else dst = "dummy";
            }
        }
        auto write = [&](const std::string& target, uint32_t mask, const std::string& value) {
            for (uint32_t c = 0; c < 4; c++)
                if (mask & (1u << c)) L(Fmt("%s.%c = %s;", target.c_str(), kSwz[c], value.c_str()));
        };
        auto writeVec = [&](const std::string& target, uint32_t mask) {
            std::string m;
            for (uint32_t c = 0; c < 4; c++) if (mask & (1u << c)) m += kSwz[c];
            if (!m.empty()) L(Fmt("%s.%s = vres.%s;", target.c_str(), m.c_str(), m.c_str()));
        };
        if (in.is_export())
        {
            writeVec(dst, vmask);
            write(dst, smask, "sres");
            write(dst, zeroMask, "0.0");
            write(dst, oneMask, "1.0");
            // Memory export: store the element now (eA describes the stream).
            uint32_t e = in.vector_dest();
            if (e >= 33 && e <= 37) L(Fmt("memExport(%uu, eM[%u]);", e - 33, e - 33));
        }
        else
        {
            if (vmask) writeVec(TempReg(in.vector_dest(), in.is_vector_dest_relative()), vmask);
            if (smask) write(TempReg(in.scalar_dest(), in.is_scalar_dest_relative()), smask, "sres");
        }

        if (in.vector_opcode() >= AluVectorOpcode::kKillEq && in.vector_opcode() <= AluVectorOpcode::kKillNe)
            L(ps ? "if (killv) discard;" : "");
        if (scalarKill)
        {
            result.kills = true;
            if (ps) L("if (sres != 0.0) discard;");
        }
        if (in.is_predicated()) L("}");
    }

    // ---------------------------------------------------------------- fetch

    // Writes `value` (a vec4 expression) to r[dst] through a fetch destination swizzle.
    void FetchDest(uint32_t dst, bool rel, uint32_t dstSwz, const std::string& value)
    {
        L("fres = " + value + ";");
        std::string reg = TempReg(dst, rel);
        for (uint32_t c = 0; c < 4; c++)
        {
            uint32_t sel = (dstSwz >> (c * 3)) & 7;
            if (sel <= 3) L(Fmt("%s.%c = fres.%c;", reg.c_str(), kSwz[c], kSwz[sel]));
            else if (sel == 4) L(Fmt("%s.%c = 0.0;", reg.c_str(), kSwz[c]));
            else if (sel == 5) L(Fmt("%s.%c = 1.0;", reg.c_str(), kSwz[c]));
        }
    }

    void VertexFetch(const VertexFetchInstruction& in)
    {
        if (in.is_predicated()) L(Fmt("if (%sp0) {", in.predicate_condition() ? "" : "!"));
        uint32_t fc = in.fetch_constant_index(), src = in.src(), srcSwz = in.src_swizzle();
        bool rounded = in.is_index_rounded();
        // mini fetches reuse the previous full fetch's constant, index and stride (their own
        // stride field is 0)
        uint32_t stride = in.stride();
        if (in.is_mini_fetch()) { fc = lastVfetchConst; src = lastVfetchSrc; srcSwz = lastVfetchSrcSwz; rounded = lastVfetchRounded; stride = lastVfetchStride; }
        else { lastVfetchConst = fc; lastVfetchSrc = src; lastVfetchSrcSwz = srcSwz; lastVfetchRounded = rounded; lastVfetchStride = stride; }
        NoteFetchDwords(fc * 2, 2);
        // The full fetch computes the index once; mini fetches reuse that value (not the register,
        // which an earlier fetch of the group may already have overwritten - e.g. skinning:
        // "vfetch r0, r0.w" followed by "vfetch_mini r6").
        std::string idx = "vfIndex";
        if (!in.is_mini_fetch())
        {
            std::string reg = Fmt("%s.%c", TempReg(src, in.is_src_relative()).c_str(), kSwz[srcSwz & 3]);
            L(Fmt("vfIndex = %s;", (rounded ? "int(floor(" + reg + " + 0.5))" : "int(floor(" + reg + "))").c_str()));
        }
        uint32_t fmt = uint32_t(in.data_format());
        if (fc < 96)
        {
            // (what the copy mode uploads for a draw: vertex index range x stride, the dwords read)
            auto& f = result.vfFlags[fc];
            uint32_t off = uint32_t(std::max(in.offset(), 0));
            bool vertexIndex = src == 0 && (srcSwz & 3) == 0 && !in.is_src_relative();
            if (!(f & 1)) { result.vfMinOff[fc] = uint16_t(off); result.vfMaxEnd[fc] = uint16_t(off + 4); result.vfStride[fc] = uint16_t(stride); }
            else
            {
                result.vfMinOff[fc] = uint16_t(std::min<uint32_t>(result.vfMinOff[fc], off));
                result.vfMaxEnd[fc] = uint16_t(std::max<uint32_t>(result.vfMaxEnd[fc], off + 4));
                result.vfStride[fc] = uint16_t(std::max<uint32_t>(result.vfStride[fc], stride));
            }
            f |= 1;
            if (!vertexIndex) f |= 2;
        }
        float expScale = std::ldexp(1.0f, in.exp_adjust());
        static const bool generic = getenv("BO3_VFETCH_GENERIC") != nullptr;   // (the old generic function, to compare)
        const bool noZero = in.signed_rf_mode() == xenos::SignedRepeatingFractionMode::kNoZero;
        std::string value = generic ? Fmt("vfetch(%u, %s, %u, %d, %u, %d, %d, %d, %.9g)", fc, idx.c_str(), stride, in.offset(),
                                          fmt, in.is_signed() ? 1 : 0, in.is_normalized() ? 1 : 0, noZero ? 1 : 0, expScale)
                                  : Fmt("%s(%u, %s, %u, %d, %.9g)", VfetchFn(fmt, in.is_signed(), in.is_normalized(), noZero).c_str(), fc, idx.c_str(), stride, in.offset(), expScale);
        FetchDest(in.dest(), in.is_dest_relative(), in.dest_swizzle(), value);
        if (in.is_predicated()) L("}");
    }

    void TextureFetch(const TextureFetchInstruction& in)
    {
        FetchOpcode op = in.opcode();
        if (in.is_predicated()) L(Fmt("if (%sp0) {", in.predicate_condition() ? "" : "!"));
        uint32_t t = in.fetch_constant_index();
        NoteFetchDwords(t * 6, 6);
        std::string srcReg = TempReg(in.src(), in.is_src_relative());
        uint32_t sw = in.src_swizzle();
        auto comp = [&](uint32_t i) { return Fmt("%s.%c", srcReg.c_str(), kSwz[(sw >> (i * 2)) & 3]); };
        switch (op)
        {
        case FetchOpcode::kTextureFetch:
        {
            result.texturesUsed |= 1u << t;
            auto dim = in.dimension();
            result.textureDim[t] = uint8_t(dim);
            // Filter overrides of the instruction (kUseFetchConst = 3 keeps the constant's).
            if (in.has_mag_filter()) result.texMag[t] = uint8_t(in.mag_filter());
            if (in.has_min_filter()) result.texMin[t] = uint8_t(in.min_filter());
            std::string lod = in.use_register_lod() ? "tlod" : ps ? "-1000.0" : "0.0";
            const bool implicitLod = lod == "-1000.0";   // (pixel shaders without a register LOD)
            float bias = in.lod_bias();
            std::string value;
            bool denorm = in.unnormalized_coordinates();
            // Texel offsets of the instruction (+-0.5 steps: the 4 taps of shadow-map PCF), in texels
            // for unnormalized coordinates, else divided by the texture size.
            static const bool noOffsets = getenv("BO3_NO_FETCH_OFFSETS") != nullptr;   // (A/B tests)
            float off[3] = { in.offset_x(), in.offset_y(), in.offset_z() };
            if (noOffsets) off[0] = off[1] = off[2] = 0;
            auto oc = [&](int i, const char* size) {
                if (off[i] == 0) return comp(i);
                return denorm ? Fmt("(%s + %.6g)", comp(i).c_str(), off[i]) : Fmt("(%s + %.6g / %s)", comp(i).c_str(), off[i], size);
            };
            std::string ts = Fmt("tsize(%u)", t), ts3 = Fmt("vec3(textureSize(tex3D[%u], 0))", t % s_texSlotsK[1]);
            switch (dim)
            {
            case xenos::FetchOpDimension::k1D:
                value = implicitLod ? Fmt("tfetch2DI(%u, vec2(%s, 0.5), %d, %.6g)", t, oc(0, (ts + ".x").c_str()).c_str(), denorm ? 1 : 0, bias)
                                    : Fmt("tfetch2DL(%u, vec2(%s, 0.5), %d, %s, %.6g)", t, oc(0, (ts + ".x").c_str()).c_str(), denorm ? 1 : 0, lod.c_str(), bias);
                break;
            case xenos::FetchOpDimension::k2D:
                value = implicitLod ? Fmt("tfetch2DI(%u, vec2(%s, %s), %d, %.6g)", t, oc(0, (ts + ".x").c_str()).c_str(), oc(1, (ts + ".y").c_str()).c_str(), denorm ? 1 : 0, bias)
                                    : Fmt("tfetch2DL(%u, vec2(%s, %s), %d, %s, %.6g)", t, oc(0, (ts + ".x").c_str()).c_str(), oc(1, (ts + ".y").c_str()).c_str(), denorm ? 1 : 0, lod.c_str(), bias);
                break;
            case xenos::FetchOpDimension::k3DOrStacked:
                value = implicitLod ? Fmt("tfetch3DI(%u, vec3(%s, %s, %s), %d, %.6g)", t, oc(0, (ts3 + ".x").c_str()).c_str(), oc(1, (ts3 + ".y").c_str()).c_str(),
                                          oc(2, (ts3 + ".z").c_str()).c_str(), denorm ? 1 : 0, bias)
                                    : Fmt("tfetch3DL(%u, vec3(%s, %s, %s), %d, %s, %.6g)", t, oc(0, (ts3 + ".x").c_str()).c_str(), oc(1, (ts3 + ".y").c_str()).c_str(),
                                          oc(2, (ts3 + ".z").c_str()).c_str(), denorm ? 1 : 0, lod.c_str(), bias);
                break;
            case xenos::FetchOpDimension::kCube:
                value = implicitLod ? Fmt("tfetchCubeI(%u, vec3(%s, %s, %s), %.6g)", t, comp(0).c_str(), comp(1).c_str(), comp(2).c_str(), bias)
                                    : Fmt("tfetchCube(%u, vec3(%s, %s, %s), %s, %.6g)", t, comp(0).c_str(), comp(1).c_str(), comp(2).c_str(), lod.c_str(), bias);
                break;
            }
            FetchDest(in.dest(), in.is_dest_relative(), in.dest_swizzle(), value);
            break;
        }
        case FetchOpcode::kSetTextureLod:
            L("tlod = " + comp(0) + ";");
            break;
        case FetchOpcode::kGetTextureComputedLod:
            FetchDest(in.dest(), in.is_dest_relative(), in.dest_swizzle(), "vec4(0.0)");
            break;
        case FetchOpcode::kGetTextureWeights:
        {
            // bilinear weights at the (offset) position: fract(texel coordinate - 0.5)
            static const bool noOffsets = getenv("BO3_NO_FETCH_OFFSETS") != nullptr;
            float ox = noOffsets ? 0 : in.offset_x(), oy = noOffsets ? 0 : in.offset_y();
            if (in.unnormalized_coordinates())
                FetchDest(in.dest(), in.is_dest_relative(), in.dest_swizzle(), Fmt("vec4(fract(vec2(%s, %s) + vec2(%.6g, %.6g) - 0.5), 0.0, 0.0)", comp(0).c_str(), comp(1).c_str(), ox, oy));
            else
                FetchDest(in.dest(), in.is_dest_relative(), in.dest_swizzle(), Fmt("vec4(fract(vec2(%s, %s) * tsize(%u) + vec2(%.6g, %.6g) - 0.5), 0.0, 0.0)", comp(0).c_str(), comp(1).c_str(), t, ox, oy));
        }
            break;
        default:
            // gradients / border colour: not needed for a first pass
            break;
        }
        if (in.is_predicated()) L("}");
    }

    // ---------------------------------------------------------------- control flow

    void ExecBody(uint32_t address, uint32_t count, uint32_t sequence)
    {
        for (uint32_t i = 0; i < count; i++)
        {
            const uint32_t* ins = code + (address + i) * 3;
            if (size_t(address + i) * 3 + 3 > dwords) { result.error = "exec past end of shader"; return; }
            bool fetch = (sequence >> (i * 2)) & 1;
            if (fetch)
            {
                auto op = FetchOpcode(ins[0] & 0x1F);
                if (op == FetchOpcode::kVertexFetch) VertexFetch(*reinterpret_cast<const VertexFetchInstruction*>(ins));
                else TextureFetch(*reinterpret_cast<const TextureFetchInstruction*>(ins));
            }
            else
                Alu(*reinterpret_cast<const AluInstruction*>(ins));
        }
    }

    std::string BoolTest(uint32_t boolAddress, bool condition)
    {
        return Fmt("(((bcv(%uu)[%u] >> %u) & 1u) %s 0u)", boolAddress / 128, (boolAddress / 32) & 3, boolAddress & 31, condition ? "!=" : "==");
    }

    void Run()
    {
        // Count control-flow instructions: they end where the first exec block starts.
        uint32_t cfEnd = dwords;
        std::vector<ControlFlowInstruction> cf;
        for (uint32_t i = 0; i * 3 + 3 <= cfEnd; i++)
        {
            ControlFlowInstruction pair[2];
            UnpackControlFlowInstructions(code + i * 3, pair);
            for (auto& c : pair)
            {
                cf.push_back(c);
                if (IsControlFlowOpcodeExec(c.opcode()))
                {
                    uint32_t a = c.exec.address();
                    if (c.exec.count() && a * 3 < cfEnd) cfEnd = a * 3;
                }
            }
        }

        // Structured shaders: exec / conditional exec blocks, forward jumps and returns (no loops or
        // calls - nearly all of them). Blocks are emitted in order; a forward jump at i to t sets a
        // flag jI and the blocks it skips are wrapped in if (!jI) - uniform branches the driver
        // optimizes like any other code. The pc state machine below is only for loops, calls and
        // backward jumps; drivers optimize it much worse (BO3_SHADER_STATE_MACHINE=1 forces it).
        bool structured = getenv("BO3_SHADER_STATE_MACHINE") == nullptr;
        size_t reach = cf.size();   // (instructions after an unconditional end that nothing jumps over are unreachable)
        // Sequencer loops (loop_start ... loop_end) that nest properly, with only exec blocks inside and no jumps / calls
        // anywhere in the program, are emitted as do { } while loops instead of the pc state machine (BO3's HUD glow
        // is two loops of 11 turns: through the state machine it cost an Adreno 650 32 ms a frame). BO3_SHADER_NO_LOOPS=1 turns it off.
        std::vector<int> loopMate(cf.size(), -1);   // loop_start <-> loop_end
        bool structLoops = false;
        {
            static const bool off = getenv("BO3_SHADER_NO_LOOPS") != nullptr;
            bool any = false, bad = off;
            std::vector<size_t> open;
            for (size_t i = 0; i < cf.size() && !bad; i++)
            {
                auto op = cf[i].opcode();
                if (op == ControlFlowOpcode::kLoopStart) { open.push_back(i); any = true; }
                else if (op == ControlFlowOpcode::kLoopEnd)
                {
                    if (open.empty()) { bad = true; break; }
                    size_t st = open.back(); open.pop_back();
                    if (cf[st].loop_start.address() != i + 1 || cf[i].loop_end.address() != st + 1) { bad = true; break; }
                    loopMate[st] = int(i); loopMate[i] = int(st);
                }
                else if (op == ControlFlowOpcode::kCondJmp || op == ControlFlowOpcode::kCondCall || op == ControlFlowOpcode::kReturn) bad = true;
                else if (!open.empty() && DoesControlFlowOpcodeEndShader(op)) bad = true;   // (a shader end inside a loop)
            }
            structLoops = any && !bad && open.empty();
        }
        {
            uint32_t maxTarget = 0;
            for (size_t i = 0; i < cf.size(); i++)
            {
                auto op = cf[i].opcode();
                if ((op == ControlFlowOpcode::kLoopStart || op == ControlFlowOpcode::kLoopEnd) && !structLoops) structured = false;
                if (op == ControlFlowOpcode::kCondCall) structured = false;
                if (op == ControlFlowOpcode::kCondJmp)
                {
                    uint32_t t = cf[i].cond_jmp.address();
                    if (t <= i) structured = false;
                    maxTarget = std::max(maxTarget, t);
                }
                if (op == ControlFlowOpcode::kExecEnd && maxTarget <= i) { reach = i + 1; break; }
            }
        }
        if (!structured && getenv("BO3_SHADER_STATS"))
        {
            // diagnostics: why a program goes through the pc state machine (drivers optimize it badly, worst on Mali)
            uint32_t ls = 0, le = 0, calls = 0, back = 0, fwd = 0, ends = 0;
            for (size_t i = 0; i < cf.size() && i < reach + 8; i++)
            {
                auto op = cf[i].opcode();
                if (op == ControlFlowOpcode::kLoopStart) ls++;
                else if (op == ControlFlowOpcode::kLoopEnd) le++;
                else if (op == ControlFlowOpcode::kCondCall) calls++;
                else if (op == ControlFlowOpcode::kCondJmp) { if (cf[i].cond_jmp.address() <= i) back++; else fwd++; }
            }
            uint64_t h = 1469598103934665603ull;
            for (uint32_t i = 0; i < dwords; i++) h = (h ^ code[i]) * 1099511628211ull;
            for (size_t i = 0; i < cf.size() && i < reach + 8; i++)
            {
                if (cf[i].opcode() == ControlFlowOpcode::kLoopStart) fprintf(stderr, "shader stats:   cf %zu loop_start address %u id %u\n", i, uint32_t(cf[i].loop_start.address()), uint32_t(cf[i].loop_start.loop_id()));
                if (cf[i].opcode() == ControlFlowOpcode::kLoopEnd) fprintf(stderr, "shader stats:   cf %zu loop_end address %u predicated_break %d\n", i, uint32_t(cf[i].loop_end.address()), int(cf[i].loop_end.is_predicated_break()));
            }
            static std::atomic<uint32_t> n{ 0 };
            if (n++ < 400) fprintf(stderr, "shader stats: state machine %s fnv %016llx cf %zu loop_start %u loop_end %u calls %u back_jumps %u fwd_jumps %u\n", ps ? "ps" : "vs", (unsigned long long)h, cf.size(), ls, le, calls, back, fwd);
        }
        if (structured)
        {
            std::vector<std::pair<uint32_t, uint32_t>> jumps;   // (source, target)
            for (size_t i = 0; i < reach; i++)
                if (cf[i].opcode() == ControlFlowOpcode::kCondJmp) jumps.push_back({ uint32_t(i), cf[i].cond_jmp.address() });
            out += "void xmain() {\n";
            for (auto& [src, tgt] : jumps) L(Fmt("bool j%u = false;", src));
            for (size_t i = 0; i < reach; i++)
            {
                const auto& c = cf[i];
                // jumps taken over this instruction
                std::string skip;
                for (auto& [src, tgt] : jumps)
                    if (src < i && tgt > i) skip += (skip.empty() ? "" : " || ") + Fmt("j%u", src);
                bool guarded = !skip.empty();
                auto open = [&]() { if (guarded) L("if (!(" + skip + ")) {"); };
                auto close = [&]() { if (guarded) L("}"); };
                switch (c.opcode())
                {
                case ControlFlowOpcode::kExec:
                case ControlFlowOpcode::kExecEnd:
                    open();
                    ExecBody(c.exec.address(), c.exec.count(), c.exec.sequence());
                    if (c.opcode() == ControlFlowOpcode::kExecEnd && i + 1 < reach) L("return;");
                    close();
                    break;
                case ControlFlowOpcode::kCondExec:
                case ControlFlowOpcode::kCondExecEnd:
                case ControlFlowOpcode::kCondExecPredClean:
                case ControlFlowOpcode::kCondExecPredCleanEnd:
                    open();
                    L("if " + BoolTest(c.cond_exec.bool_address(), c.cond_exec.condition()) + " {");
                    ExecBody(c.cond_exec.address(), c.cond_exec.count(), c.cond_exec.sequence());
                    L("}");
                    if (DoesControlFlowOpcodeEndShader(c.opcode()) && i + 1 < reach) L("return;");
                    close();
                    break;
                case ControlFlowOpcode::kCondExecPred:
                case ControlFlowOpcode::kCondExecPredEnd:
                    open();
                    L(Fmt("if (p0 == %s) {", c.cond_exec_pred.condition() ? "true" : "false"));
                    ExecBody(c.cond_exec_pred.address(), c.cond_exec_pred.count(), c.cond_exec_pred.sequence());
                    L("}");
                    if (DoesControlFlowOpcodeEndShader(c.opcode()) && i + 1 < reach) L("return;");
                    close();
                    break;
                case ControlFlowOpcode::kLoopStart:
                {
                    // (the state machine's semantics: count = low byte, aL from bits 8-15, step = signed bits 16-23)
                    uint32_t id = c.loop_start.loop_id();
                    L(Fmt("{ uint lc%zu = lcv(%uu)[%u]; int lcnt%zu = int(lc%zu & 0xFFu); int lstep%zu = bitfieldExtract(int(lc%zu), 16, 8); int lsave%zu = aL;",
                          i, id / 4, id % 4, i, i, i, i, i));
                    L(Fmt("  aL = int((lc%zu >> 8) & 0xFFu);", i));
                    L(Fmt("  if (lcnt%zu != 0) { do {", i));
                    break;
                }
                case ControlFlowOpcode::kLoopEnd:
                {
                    size_t st = size_t(loopMate[i]);
                    std::string brk = c.loop_end.is_predicated_break() ? Fmt("p0 == %s", c.loop_end.condition() ? "true" : "false") : "false";
                    L(Fmt("  lcnt%zu--; aL += lstep%zu;", st, st));
                    L(Fmt("  } while (lcnt%zu > 0 && !(%s)); }", st, brk.c_str()));
                    L(Fmt("  aL = lsave%zu; }", st));
                    break;
                }
                case ControlFlowOpcode::kCondJmp:
                {
                    std::string cond = c.cond_jmp.is_unconditional() ? "true" :
                                       c.cond_jmp.is_predicated() ? Fmt("p0 == %s", c.cond_jmp.condition() ? "true" : "false") :
                                       BoolTest(c.cond_jmp.bool_address(), c.cond_jmp.condition());
                    open();
                    L(Fmt("j%zu = %s;", i, cond.c_str()));
                    close();
                    break;
                }
                case ControlFlowOpcode::kReturn:   // (no calls: the end of the shader)
                    open();
                    L("return;");
                    close();
                    break;
                default:
                    break;
                }
            }
            out += "}\n";
            return;
        }

        out += "void xmain() {\n";
        out += "    int pc = 0;\n";
        out += "    int loopDepth = 0; int loopCount[4]; int loopStep[4]; int aLStack[4];\n";
        out += "    int callDepth = 0; int callStack[4];\n";
        out += "    while (true) {\n";
        out += "    switch (pc) {\n";
        for (uint32_t i = 0; i < cf.size(); i++)
        {
            const auto& c = cf[i];
            out += Fmt("    case %u:\n", i);
            switch (c.opcode())
            {
            case ControlFlowOpcode::kExec:
            case ControlFlowOpcode::kExecEnd:
                ExecBody(c.exec.address(), c.exec.count(), c.exec.sequence());
                if (c.opcode() == ControlFlowOpcode::kExecEnd) L("return;");
                break;
            case ControlFlowOpcode::kCondExec:
            case ControlFlowOpcode::kCondExecEnd:
            case ControlFlowOpcode::kCondExecPredClean:
            case ControlFlowOpcode::kCondExecPredCleanEnd:
                L("if " + BoolTest(c.cond_exec.bool_address(), c.cond_exec.condition()) + " {");
                ExecBody(c.cond_exec.address(), c.cond_exec.count(), c.cond_exec.sequence());
                L("}");
                if (DoesControlFlowOpcodeEndShader(c.opcode())) L("return;");
                break;
            case ControlFlowOpcode::kCondExecPred:
            case ControlFlowOpcode::kCondExecPredEnd:
                L(Fmt("if (p0 == %s) {", c.cond_exec_pred.condition() ? "true" : "false"));
                ExecBody(c.cond_exec_pred.address(), c.cond_exec_pred.count(), c.cond_exec_pred.sequence());
                L("}");
                if (DoesControlFlowOpcodeEndShader(c.opcode())) L("return;");
                break;
            case ControlFlowOpcode::kLoopStart:
            {
                uint32_t id = c.loop_start.loop_id();
                L(Fmt("{ uint lc = lcv(%uu)[%u];", id / 4, id % 4));
                L("  if (loopDepth < 4) { aLStack[loopDepth] = aL; loopCount[loopDepth] = int(lc & 0xFFu);");
                L("    loopStep[loopDepth] = bitfieldExtract(int(lc), 16, 8);");
                L("    aL = int((lc >> 8) & 0xFFu);");
                L("    loopDepth++; }");
                L(Fmt("  if ((lc & 0xFFu) == 0u) { loopDepth--; aL = aLStack[loopDepth]; pc = %u; continue; } }", c.loop_start.address()));
                break;
            }
            case ControlFlowOpcode::kLoopEnd:
            {
                std::string brk = c.loop_end.is_predicated_break() ? Fmt("p0 == %s", c.loop_end.condition() ? "true" : "false") : "false";
                L("if (loopDepth > 0) { int d = loopDepth - 1; loopCount[d]--; aL += loopStep[d];");
                L(Fmt("  if (loopCount[d] > 0 && !(%s)) { pc = %u; continue; }", brk.c_str(), c.loop_end.address()));
                L("  loopDepth--; aL = aLStack[loopDepth]; }");
                break;
            }
            case ControlFlowOpcode::kCondCall:
            {
                std::string cond = c.cond_call.is_unconditional() ? "true" :
                                   c.cond_call.is_predicated() ? Fmt("p0 == %s", c.cond_call.condition() ? "true" : "false") :
                                   BoolTest(c.cond_call.bool_address(), c.cond_call.condition());
                L(Fmt("if (%s && callDepth < 4) { callStack[callDepth++] = %u; pc = %u; continue; }", cond.c_str(), i + 1, c.cond_call.address()));
                break;
            }
            case ControlFlowOpcode::kReturn:
                L("if (callDepth > 0) { pc = callStack[--callDepth]; continue; }");
                L("return;");
                break;
            case ControlFlowOpcode::kCondJmp:
            {
                std::string cond = c.cond_jmp.is_unconditional() ? "true" :
                                   c.cond_jmp.is_predicated() ? Fmt("p0 == %s", c.cond_jmp.condition() ? "true" : "false") :
                                   BoolTest(c.cond_jmp.bool_address(), c.cond_jmp.condition());
                L(Fmt("if (%s) { pc = %u; continue; }", cond.c_str(), c.cond_jmp.address()));
                break;
            }
            default:
                break;   // nop, alloc, mark vs fetch done
            }
        }
        out += "    default: break;\n";
        out += "    }\n";
        out += "    return;\n";
        out += "    }\n";
        out += "}\n";
    }
};

const char* kCommon = R"(#version 460
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_spirv_intrinsics : require
// Keep inf / nan / signed zero exactly (SPV_KHR_float_controls SignedZeroInfNanPreserve): the Xenos
// math emulation below tests isinf / isnan, which the driver's compiler may otherwise fold away
// (then NaNs reach the pixels: black specks on skinned characters on Adreno).
// (light shaders, XLITE: neither this nor the Xenos multiply rules - faster, rarely different)
#if !defined(XLITE) && !defined(NO_FLOAT_CONTROLS)
spirv_execution_mode(extensions = ["SPV_KHR_float_controls"], capabilities = [4466], 4461, 32);
#endif

// Guest physical memory (512 MiB). Every index is masked to it: Xenos addresses are 29-bit
// physical, and a garbage fetch constant must not fault the host GPU.
layout(set = 0, binding = 0, std430) MEM_QUALIFIER buffer GuestMemory { uint mem[]; };
#ifdef MEM_TEXELS
layout(set = 0, binding = 3) uniform utextureBuffer memT;
#define MEMR(i) texelFetch(memT, int(i)).x
#else
#define MEMR(i) mem[i]
#endif
#ifdef CONST_RING
// One uniform buffer over the whole constants ring, bound once: a draw's block starts at drawInfo.x (in uvec4s) of its
// stage's push constants, so no descriptor changes between draws. Block: c[256], fetch[48], bool[2], loop[8].
#ifdef CONST_RING_SSBO
layout(set = 0, binding = BINDING_STATE, std430) readonly buffer StageState { uvec4 ring[]; };
#else
layout(set = 0, binding = BINDING_STATE, std140) uniform StageState { uvec4 ring[RING_VEC4]; };
#endif
#else
layout(set = 0, binding = BINDING_STATE, std140) uniform StageState {
    vec4 c[256];
    uvec4 fetchc[48];
    uvec4 boolc[2];
    uvec4 loopc[8];
};
#endif
// per-draw values: push constants (vertex stage at 0, pixel stage at 64)
layout(push_constant) uniform DrawConsts {
    layout(offset = PUSH_OFFSET) vec4 ndcScale;
    vec4 ndcOffset;
    uvec4 drawInfo;
    uvec4 psInfo;
};
layout(set = 1, binding = 0) uniform sampler2D tex2D[32];
layout(set = 1, binding = 1) uniform sampler3D tex3D[32];
layout(set = 1, binding = 2) uniform samplerCube texCube[32];

vec4 r[NUM_TEMPS];
int a0 = 0, aL = 0, a0n = 0, vfIndex = 0;
bool p0 = false, p0n = false, killv = false;
float ps = 0.0, sres = 0.0, sA = 0.0, sB = 0.0, tlod = 0.0;
vec4 vres = vec4(0.0), vA = vec4(0.0), vB = vec4(0.0), fres = vec4(0.0), dummy = vec4(0.0);

#ifdef CONST_RING
vec4 cc(uint i) { return uintBitsToFloat(ring[drawInfo.x + i]); }
uvec4 fcv(uint k) { return ring[drawInfo.x + 256u + k]; }
uvec4 bcv(uint k) { return ring[drawInfo.x + 304u + k]; }
uvec4 lcv(uint k) { return ring[drawInfo.x + 306u + k]; }
#else
vec4 cc(uint i) { return c[i]; }
uvec4 fcv(uint k) { return fetchc[k]; }
uvec4 bcv(uint k) { return boolc[k]; }
uvec4 lcv(uint k) { return loopc[k]; }
#endif
uint fetchDword(uint i) { return fcv(i >> 2)[i & 3u]; }

// ---- memory export (Xenia's semantics). eA holds integers in float mantissas (2^23 bias):
// x = base address in dwords (bits 30-31 = 01), y = base index, z = format, w = element count.
vec4 eA = vec4(0.0);
vec4 eM[5];
uint mxSwap(uint v, uint e) {
    // bitfield insert / extract instead of shift-and-mask chains: Intel's Windows driver (UHD 600) miscompiles the
    // classic byte-swap expression (0x5A5A1234 came out as 0x34121234 - broken geometry and textures)
    if (e == 1u) return bitfieldInsert(bitfieldInsert(bitfieldInsert(bitfieldExtract(v, 8, 8), v, 8, 8), bitfieldExtract(v, 24, 8), 16, 8), v >> 16, 24, 8);
    if (e == 2u) return bitfieldInsert(bitfieldInsert(bitfieldInsert(bitfieldExtract(v, 24, 8), bitfieldExtract(v, 16, 8), 8, 8), bitfieldExtract(v, 8, 8), 16, 8), v, 24, 8);
    if (e == 3u) return bitfieldInsert(v >> 16, v, 16, 16);
    return v;
}
uint mxPack(float v, bool sgn, bool integer, uint bits) {
    float m = float((1u << bits) - 1u), h = float((1u << (bits - 1u)) - 1u);
    if (sgn) {
        float f = integer ? clamp(v, -h - 1.0, h) : clamp(v, -1.0, 1.0) * h;
        return uint(int(f + (f < 0.0 ? -0.5 : 0.5))) & ((1u << bits) - 1u);
    }
    float f = integer ? clamp(v, 0.0, m) : clamp(v, 0.0, 1.0) * m;
    return uint(f + 0.5);
}
void memExport(uint k, vec4 v) {
#ifdef MEMEXPORT
    uvec4 a = floatBitsToUint(eA);
    if ((a.x >> 30) != 1u || (a.y >> 23) != 0x96u || (a.z >> 23) != 0x96u || (a.w >> 23) != 0x96u) return;
    uint index = (a.y & 0x7FFFFFu) + k;
    if (index >= (a.w & 0x7FFFFFu)) return;
    uint fmt = (a.z >> 8) & 63u, endian = a.z & 7u;
    bool sgn = ((a.z >> 16) & 1u) != 0u, integer = ((a.z >> 17) & 1u) != 0u;
    if (((a.z >> 19) & 1u) != 0u) v = v.zyxw;
    uvec4 w = uvec4(0u);
    uint n = 1u;
    switch (fmt) {
    case 6u: w.x = mxPack(v.x, sgn, integer, 8u) | (mxPack(v.y, sgn, integer, 8u) << 8) | (mxPack(v.z, sgn, integer, 8u) << 16) | (mxPack(v.w, sgn, integer, 8u) << 24); break;
    case 7u: w.x = mxPack(v.x, sgn, integer, 10u) | (mxPack(v.y, sgn, integer, 10u) << 10) | (mxPack(v.z, sgn, integer, 10u) << 20) | (mxPack(v.w, sgn, integer, 2u) << 30); break;
    case 25u: w.x = mxPack(v.x, sgn, integer, 16u) | (mxPack(v.y, sgn, integer, 16u) << 16); break;
    case 26u: w.x = mxPack(v.x, sgn, integer, 16u) | (mxPack(v.y, sgn, integer, 16u) << 16);
              w.y = mxPack(v.z, sgn, integer, 16u) | (mxPack(v.w, sgn, integer, 16u) << 16); n = 2u; break;
    case 31u: w.x = packHalf2x16(v.xy); break;
    case 32u: w.x = packHalf2x16(v.xy); w.y = packHalf2x16(v.zw); n = 2u; break;
    case 36u: w.x = floatBitsToUint(v.x); break;
    case 37u: w.xy = floatBitsToUint(v.xy); n = 2u; break;
    case 38u: w = floatBitsToUint(v); n = 4u; break;
    default: return;   // 8/16-bit elements would need sub-dword stores
    }
    // 8-in-64 / 8-in-128: reorder dwords, then 8-in-32
    if (endian == 4u) { w = w.yxwz; endian = 2u; }
    else if (endian == 5u) { w = w.wzyx; endian = 2u; }
    uint addr = ((a.x & 0x3FFFFFFFu) + index * n);   // in dwords
    for (uint i = 0u; i < n; i++) mem[(addr + i) & 0x7FFFFFFu] = mxSwap(w[i], endian);
#endif
}

// Xenos "legacy" multiply: 0 * anything (including inf/nan) = 0.
#ifdef XLITE
float xmul1(float a, float b) { return a * b; }
vec4 xmul(vec4 a, vec4 b) { return a * b; }
#elif defined(XMUL_EXACT)
float xmul1(float a, float b) { return (a == 0.0 || b == 0.0) ? 0.0 : a * b; }
vec4 xmul(vec4 a, vec4 b) {
    return mix(a * b, vec4(0.0), bvec4(uvec4(equal(a, vec4(0.0))) | uvec4(equal(b, vec4(0.0)))));
}
#else
// (the only products that differ from a plain multiply are 0 * inf / 0 * nan, which are NaN there: a NaN product becomes 0 - one multiply, one
// test and one select instead of two compares, an or and a select; a NaN times a non-zero value is 0 here instead of NaN, which only hides a bad pixel)
float xmul1(float a, float b) { float m = a * b; return isnan(m) ? 0.0 : m; }
vec4 xmul(vec4 a, vec4 b) { vec4 m = a * b; return mix(m, vec4(0.0), isnan(m)); }
#endif
float xdot4(vec4 a, vec4 b) { vec4 m = xmul(a, b); return (m.x + m.y) + (m.z + m.w); }
#ifdef XLITE
// (light shaders: clamped to finite values with min / max, no isinf tests - those need the exact inf the float-controls mode keeps)
float xlogc(float a) { return max(log2(a), -3.402823466e38); }
float xrcpc(float a) { return clamp(1.0 / a, -3.402823466e38, 3.402823466e38); }
float xrcpf(float a) { float v = 1.0 / a; return abs(v) > 3.402823466e38 ? 0.0 : v; }
float xrsqc(float a) { return min(inversesqrt(a), 3.402823466e38); }
float xrsqf(float a) { float v = inversesqrt(a); return v > 3.402823466e38 ? 0.0 : v; }
#else
float xlogc(float a) { float l = log2(a); return isinf(l) && l < 0.0 ? -3.402823466e38 : l; }
float xrcpc(float a) { float v = 1.0 / a; return isinf(v) ? (v > 0.0 ? 3.402823466e38 : -3.402823466e38) : v; }
float xrcpf(float a) { float v = 1.0 / a; return isinf(v) ? 0.0 : v; }
float xrsqc(float a) { float v = inversesqrt(a); return isinf(v) ? 3.402823466e38 : v; }
float xrsqf(float a) { float v = inversesqrt(a); return isinf(v) ? 0.0 : v; }
#endif

// CUBE: src0 = (z, z, x, y) and src1 = (y, x, z, z) in the usual usage; result = (tc, sc, 2*ma, face).
vec4 xcube(vec4 a, vec4 b) {
    // D3D asm: cube rD, rS.zzxy, rS.yxzz -> direction (x, y, z) = (a.z, a.w, a.x)
    vec3 v = vec3(a.z, a.w, a.x);
    vec3 av = abs(v);
    float ma, sc, tc, face;
    if (av.z >= av.x && av.z >= av.y) { ma = v.z; face = v.z < 0.0 ? 5.0 : 4.0; sc = v.z < 0.0 ? -v.x : v.x; tc = -v.y; }
    else if (av.y >= av.x) { ma = v.y; face = v.y < 0.0 ? 3.0 : 2.0; sc = v.x; tc = v.y < 0.0 ? -v.z : v.z; }
    else { ma = v.x; face = v.x < 0.0 ? 1.0 : 0.0; sc = v.x < 0.0 ? v.z : -v.z; tc = -v.y; }
    return vec4(tc, sc, 2.0 * abs(ma), face);
}

uint swapE(uint v, uint e) {
    // bitfield insert / extract instead of shift-and-mask chains: Intel's Windows driver (UHD 600) miscompiles the
    // classic byte-swap expression (0x5A5A1234 came out as 0x34121234 - broken geometry and textures)
    // (e == 2, a full 32-bit swap, is what nearly every guest buffer uses: tested first)
    if (e == 2u) return bitfieldInsert(bitfieldInsert(bitfieldInsert(bitfieldExtract(v, 24, 8), bitfieldExtract(v, 16, 8), 8, 8), bitfieldExtract(v, 8, 8), 16, 8), v, 24, 8);
    if (e == 1u) return bitfieldInsert(bitfieldInsert(bitfieldInsert(bitfieldExtract(v, 8, 8), v, 8, 8), bitfieldExtract(v, 24, 8), 16, 8), v >> 16, 24, 8);
    if (e == 3u) return bitfieldInsert(v >> 16, v, 16, 16);
    return v;
}

float unpackComp(uint v, uint off, uint width, int isSigned, int normalized, int noZero) {
    float f;
    if (isSigned != 0) {
        int iv = bitfieldExtract(int(v), int(off), int(width));
        f = float(iv);
        if (normalized != 0) {
            float s = float((1u << (width - 1u)) - 1u) + (noZero != 0 ? 0.5 : 0.0);
            f = noZero != 0 ? (f + 0.5) / s : max(f / s, -1.0);
        }
    } else {
        f = float(bitfieldExtract(v, int(off), int(width)));
        if (normalized != 0) f /= float((1u << width) - 1u);
    }
    return f;
}

vec4 vfetch(uint fc, int index, uint stride, int offset, uint fmt, int isSigned, int normalized, int noZero, float expScale) {
    uint d0 = fetchDword(fc * 2u), d1 = fetchDword(fc * 2u + 1u);
    uint base = d0 >> 2;
    uint e = d1 & 3u;
    uint a = base + uint(index) * stride + uint(offset);
    vec4 v = vec4(0.0, 0.0, 0.0, 1.0);
    uint w0 = swapE(MEMR((a) & 0x7FFFFFFu), e);
    switch (fmt) {
    case 6u:  v = vec4(unpackComp(w0, 0u, 8u, isSigned, normalized, noZero), unpackComp(w0, 8u, 8u, isSigned, normalized, noZero),
                       unpackComp(w0, 16u, 8u, isSigned, normalized, noZero), unpackComp(w0, 24u, 8u, isSigned, normalized, noZero)); break;
    case 7u:  v = vec4(unpackComp(w0, 0u, 10u, isSigned, normalized, noZero), unpackComp(w0, 10u, 10u, isSigned, normalized, noZero),
                       unpackComp(w0, 20u, 10u, isSigned, normalized, noZero), unpackComp(w0, 30u, 2u, isSigned, normalized, noZero)); break;
    case 16u: v = vec4(unpackComp(w0, 0u, 11u, isSigned, normalized, noZero), unpackComp(w0, 11u, 11u, isSigned, normalized, noZero),
                       unpackComp(w0, 22u, 10u, isSigned, normalized, noZero), 1.0); break;
    case 17u: v = vec4(unpackComp(w0, 0u, 10u, isSigned, normalized, noZero), unpackComp(w0, 10u, 11u, isSigned, normalized, noZero),
                       unpackComp(w0, 21u, 11u, isSigned, normalized, noZero), 1.0); break;
    case 25u: v = vec4(unpackComp(w0, 0u, 16u, isSigned, normalized, noZero), unpackComp(w0, 16u, 16u, isSigned, normalized, noZero), 0.0, 1.0); break;
    case 26u: { uint w1 = swapE(MEMR((a + 1u) & 0x7FFFFFFu), e);
                v = vec4(unpackComp(w0, 0u, 16u, isSigned, normalized, noZero), unpackComp(w0, 16u, 16u, isSigned, normalized, noZero),
                         unpackComp(w1, 0u, 16u, isSigned, normalized, noZero), unpackComp(w1, 16u, 16u, isSigned, normalized, noZero)); break; }
    case 31u: v = vec4(unpackHalf2x16(w0), 0.0, 1.0); break;
    case 32u: { uint w1 = swapE(MEMR((a + 1u) & 0x7FFFFFFu), e); v = vec4(unpackHalf2x16(w0), unpackHalf2x16(w1)); break; }
    case 33u: v = vec4(isSigned != 0 ? float(int(w0)) : float(w0), 0.0, 0.0, 1.0); break;
    case 34u: { uint w1 = swapE(MEMR((a + 1u) & 0x7FFFFFFu), e);
                v = isSigned != 0 ? vec4(float(int(w0)), float(int(w1)), 0.0, 1.0) : vec4(float(w0), float(w1), 0.0, 1.0); break; }
    case 35u: { uvec4 w = uvec4(w0, swapE(MEMR((a + 1u) & 0x7FFFFFFu), e), swapE(MEMR((a + 2u) & 0x7FFFFFFu), e), swapE(MEMR((a + 3u) & 0x7FFFFFFu), e));
                v = isSigned != 0 ? vec4(ivec4(w)) : vec4(w); break; }
    case 36u: v = vec4(uintBitsToFloat(w0), 0.0, 0.0, 1.0); break;
    case 37u: v = vec4(uintBitsToFloat(w0), uintBitsToFloat(swapE(MEMR((a + 1u) & 0x7FFFFFFu), e)), 0.0, 1.0); break;
    case 38u: v = vec4(uintBitsToFloat(w0), uintBitsToFloat(swapE(MEMR((a + 1u) & 0x7FFFFFFu), e)), uintBitsToFloat(swapE(MEMR((a + 2u) & 0x7FFFFFFu), e)), uintBitsToFloat(swapE(MEMR((a + 3u) & 0x7FFFFFFu), e))); break;
    case 57u: v = vec4(uintBitsToFloat(w0), uintBitsToFloat(swapE(MEMR((a + 1u) & 0x7FFFFFFu), e)), uintBitsToFloat(swapE(MEMR((a + 2u) & 0x7FFFFFFu), e)), 1.0); break;
    }
    if (fmt == 33u || fmt == 34u || fmt == 35u) { if (normalized != 0) v *= isSigned != 0 ? 1.0 / 2147483647.0 : 1.0 / 4294967295.0; }
    return v * expScale;
}

// Texture size from the fetch constant (dword 2) - the host image may be bigger (scaled resolves).
uint fetchDword(uint t, uint d) { uint i = t * 6u + d; return fcv(i >> 2)[i & 3u]; }
vec2 tsize(uint t) { uint s = fetchDword(t, 2u); return vec2(float((s & 0x1FFFu) + 1u), float(((s >> 13) & 0x1FFFu) + 1u)); }
vec4 tfetch2D(uint t, vec2 uv, int denorm, float lod, float bias) {
    if (denorm != 0) uv /= tsize(t);
    return lod < -999.0 ? TEX2D_IMPLICIT : textureLod(tex2D[t], uv, lod + bias);
}
vec4 tfetch3D(uint t, vec3 uvw, int denorm, float lod, float bias) {
    if (denorm != 0) uvw /= vec3(textureSize(tex3D[t], 0));
    return lod < -999.0 ? TEX3D_IMPLICIT : textureLod(tex3D[t], uvw, lod + bias);
}
// (the implicit-LOD marker is a compile-time property of the instruction: separate functions, so the shader holds one sample instruction per fetch, not two
// behind a float compare that spirv-opt may not fold)
vec4 tfetch2DI(uint t, vec2 uv, int denorm, float bias) {
    if (denorm != 0) uv /= tsize(t);
    return TEX2D_IMPLICIT;
}
vec4 tfetch2DL(uint t, vec2 uv, int denorm, float lod, float bias) {
    if (denorm != 0) uv /= tsize(t);
    return textureLod(tex2D[t], uv, lod + bias);
}
vec4 tfetch3DI(uint t, vec3 uvw, int denorm, float bias) {
    if (denorm != 0) uvw /= vec3(textureSize(tex3D[t], 0));
    return TEX3D_IMPLICIT;
}
vec4 tfetch3DL(uint t, vec3 uvw, int denorm, float lod, float bias) {
    if (denorm != 0) uvw /= vec3(textureSize(tex3D[t], 0));
    return textureLod(tex3D[t], uvw, lod + bias);
}
// Xenos cube coordinates come from the CUBE instruction: (tc, sc, 2*ma, face) with sc/tc
// already divided-ready; reconstruct a direction for the host cube map.
vec4 tfetchCube(uint t, vec3 coord, float lod, float bias) {
    // D3D passes sc/tc as sc / (2|ma|) + 1.5, i.e. in [1, 2] (Xenia: * 2 - 3)
    vec2 st = coord.xy * 2.0 - 3.0;
    float face = coord.z;
    vec3 d;
    int f = int(face + 0.5);
    if (f == 0) d = vec3(1.0, -st.y, -st.x);
    else if (f == 1) d = vec3(-1.0, -st.y, st.x);
    else if (f == 2) d = vec3(st.x, 1.0, st.y);
    else if (f == 3) d = vec3(st.x, -1.0, -st.y);
    else if (f == 4) d = vec3(st.x, -st.y, 1.0);
    else d = vec3(-st.x, -st.y, -1.0);
    return lod < -999.0 ? TEXCUBE_IMPLICIT : textureLod(texCube[t], d, lod + bias);
}
vec4 tfetchCubeI(uint t, vec3 coord, float bias) {
    vec2 st = coord.xy * 2.0 - 3.0;
    int f = int(coord.z + 0.5);
    vec3 d;
    if (f == 0) d = vec3(1.0, -st.y, -st.x);
    else if (f == 1) d = vec3(-1.0, -st.y, st.x);
    else if (f == 2) d = vec3(st.x, 1.0, st.y);
    else if (f == 3) d = vec3(st.x, -1.0, -st.y);
    else if (f == 4) d = vec3(st.x, -st.y, 1.0);
    else d = vec3(-st.x, -st.y, -1.0);
    return TEXCUBE_IMPLICIT;
}
)";
}

static int s_vkMinor = 3;
void ShaderTranslatorSetTexSlots(uint32_t n2d, uint32_t n3d, uint32_t ncube)
{
    s_texSlotsK[0] = std::clamp<uint32_t>(n2d, 1, 32);
    s_texSlotsK[1] = std::clamp<uint32_t>(n3d, 1, 32);
    s_texSlotsK[2] = std::clamp<uint32_t>(ncube, 1, 32);
    s_texSlots = s_texSlotsK[0];
}
static uint32_t s_ringVec4 = 0;
static bool s_ringSsbo = false;
void ShaderTranslatorSetConstRing(uint32_t ringVec4, bool ssbo) { s_ringVec4 = ringVec4; s_ringSsbo = ssbo; }
void ShaderTranslatorSetStores(bool vertex, bool fragment) { s_vsStores = vertex; s_psStores = fragment; }
static bool s_floatControls = true;
static bool s_finitePos = false;
static bool s_memTexels = false;
void ShaderTranslatorSetMemTexels(bool on) { s_memTexels = on; }
void ShaderTranslatorSetDevice(int vulkanMinor, bool floatControls) { s_vkMinor = vulkanMinor; s_floatControls = floatControls; }
void ShaderTranslatorSetFinitePosition(bool on) { s_finitePos = on; }

TranslatedShader TranslateShader(bool pixel, const uint32_t* code, uint32_t dwords)
{
    Translator t{ pixel, code, dwords };
    t.result.pixel = pixel;
    t.Run();
    if (getenv("BO3_KEEP_PS_LINES")) t.psRead = true;
    {
        // drop (or unmark) the lines that only matter when the previous scalar result is read somewhere
        std::string o;
        o.reserve(t.out.size());
        for (size_t p = 0; p < t.out.size();)
        {
            size_t e = t.out.find('\n', p);
            if (e == std::string::npos) e = t.out.size() - 1;
            const bool mark = e - p > 8 && t.out[p + 8] == '\x01';
            if (!mark) o.append(t.out, p, e + 1 - p);
            else if (t.psRead) { o.append(t.out, p, 8); o.append(t.out, p + 9, e - p - 8); }
            p = e + 1;
        }
        t.out = std::move(o);
    }
    std::string head = kCommon;
    auto replaceAll = [&](const std::string& a, const std::string& b) {
        for (size_t p; (p = head.find(a)) != std::string::npos;) head.replace(p, a.size(), b);
    };
    replaceAll("BINDING_STATE", pixel ? "2" : "1");
    replaceAll("PUSH_OFFSET", pixel ? "64" : "0");
    // GPUs without storage writes in this stage (vertexPipelineStoresAndAtomics / fragmentStoresAndAtomics:
    // some Mali / PowerVR drivers): exports are dropped - the shader still builds, its memory writes are lost
    const bool canStore = pixel ? s_psStores : s_vsStores;
    if (t.result.memexports && !canStore)
        replaceAll("for (uint i = 0u; i < n; i++) mem[(addr + i) & 0x7FFFFFFu] = mxSwap(w[i], endian);", "if (n == 0u) return;");
    replaceAll("MEM_QUALIFIER", t.result.memexports && canStore ? "" : "readonly");
    if (t.result.memexports) head.insert(head.find('\n') + 1, "#define MEMEXPORT 1\n");
    if (ShaderTranslatorLite()) head.insert(head.find('\n') + 1, "#define XLITE 1\n");
    if (getenv("BO3_XMUL_EXACT")) head.insert(head.find('\n') + 1, "#define XMUL_EXACT 1\n");
    if (s_ringVec4) { head.insert(head.find('\n') + 1, s_ringSsbo ? "#define CONST_RING 1\n#define CONST_RING_SSBO 1\n" : "#define CONST_RING 1\n"); replaceAll("RING_VEC4", std::to_string(s_ringVec4)); }
    if (static const bool noVf = getenv("BO3_DBG_NO_VFETCH") != nullptr; noVf)   // (diagnostics: vertex fetch costs nothing - what the shaders' ALU work is)
        replaceAll("float expScale) {\n    uint d0", "float expScale) {\n    if (true) return vec4(0.25, 0.5, 0.75, 1.0) * expScale;\n    uint d0");
    if (!s_floatControls) head.insert(head.find('\n') + 1, "#define NO_FLOAT_CONTROLS 1\n");
    if (s_finitePos) head.insert(head.find('\n') + 1, "#define FINITE_POS 1\n");
    if (s_memTexels && !t.result.memexports) head.insert(head.find('\n') + 1, "#define MEM_TEXELS 1\n");
    // Pixel shaders receive the 16 interpolators in r0..r15.
    const uint32_t numTemps = t.relativeTemps ? 64u : std::max(t.maxTemp + 1, pixel ? 16u : 1u);
    replaceAll("NUM_TEMPS", std::to_string(numTemps));
    // Implicit-LOD sampling only exists in fragment shaders.
    replaceAll("TEX2D_IMPLICIT", pixel ? "texture(tex2D[t], uv, bias)" : "textureLod(tex2D[t], uv, bias)");
    replaceAll("TEX3D_IMPLICIT", pixel ? "texture(tex3D[t], uvw, bias)" : "textureLod(tex3D[t], uvw, bias)");
    replaceAll("TEXCUBE_IMPLICIT", pixel ? "texture(texCube[t], d, bias)" : "textureLod(texCube[t], d, bias)");
    {
        const char* names[3] = { "tex2D", "tex3D", "texCube" };
        for (int k = 0; k < 3; k++)
        {
            if (s_texSlotsK[k] >= 32) continue;
            const std::string n = std::to_string(s_texSlotsK[k]), a = names[k];
            replaceAll(a + "[32];", a + "[" + n + "];");
            replaceAll(a + "[t]", a + "[t % " + n + "u]");
        }
    }

    std::string io;
    std::string mainFn;
    if (!pixel)
    {
        io = "#ifdef MX_COMPUTE\nvec4 oInterp[16];\n#else\nlayout(location = 0) out vec4 oInterp[16];\n#endif\n"
             "vec4 oPos = vec4(0.0, 0.0, 0.0, 1.0);\nvec4 oPointSize = vec4(0.0);\n";
        mainFn = R"(
// The index buffer address comes as the draw's first instance (it changes with almost every
// draw; in the push constants it re-sent them every time).
uint fetchIndex(uint i) {
#ifdef MX_COMPUTE
    uint base = psInfo.x, flags = drawInfo.y, e = drawInfo.z;   // (compute: the index buffer address comes in the push constants)
#else
    uint base = uint(gl_InstanceIndex), flags = drawInfo.y, e = drawInfo.z;
#endif
    if ((flags & 1u) == 0u) return i;
    if ((flags & 2u) != 0u) return swapE(MEMR(((base >> 2) + i) & 0x7FFFFFFu), e);
    uint byteAddr = base + i * 2u;
    uint w = swapE(MEMR((byteAddr >> 2) & 0x7FFFFFFu), e);
    return (byteAddr & 2u) != 0u ? (w >> 16) : (w & 0xFFFFu);
}

// one guest vertex: the translated shader for guest vertex i (of the draw)
void runVertex(uint i) {
ZERO_TEMPS    ZERO_INTERP    oPos = vec4(0.0, 0.0, 0.0, 1.0);
    r[0].x = float(fetchIndex(i) + drawInfo.w);
    xmain();
}
#ifdef FINITE_POS
// Mali's compiler cannot select a position that is a constant NaN (LLVM ERROR in vkCreateGraphicsPipelines, seen on a Mali-G610 r32p1):
// a vertex the game throws away on purpose with a NaN position is sent far outside the clip volume instead. Tested on the bits so
// that no fast-math rule can remove the test.
vec4 hostPos() {
    vec4 p = vec4(oPos.xy * ndcScale.xy + oPos.ww * ndcOffset.xy, oPos.z * ndcScale.z + oPos.w * ndcOffset.z, oPos.w);
    uvec4 b = floatBitsToUint(p) & 0x7FFFFFFFu;
    if (any(greaterThan(b, uvec4(0x7F800000u)))) p = vec4(1.0e30, 1.0e30, 1.0e30, 1.0);
    return p;
}
#else
vec4 hostPos() { return vec4(oPos.xy * ndcScale.xy + oPos.ww * ndcOffset.xy, oPos.z * ndcScale.z + oPos.w * ndcOffset.z, oPos.w); }
#endif

#if defined(MX_COMPUTE)
// Memory export on a GPU whose vertex shaders cannot write storage buffers: the guest vertex shader runs as a compute
// shader, one invocation per guest vertex (psInfo.x = index buffer address, psInfo.y = vertex count); only its memory
// writes matter.
layout(local_size_x = 64) in;
void main() {
    uint i = gl_GlobalInvocationID.x;
    if (i >= psInfo.y) return;
    runVertex(i);
}
#elif defined(PRIM_RECT)
// No geometry shaders (Mali, PowerVR...): a rect list drawn as 6 host vertices per rectangle. Each
// runs the guest shader for the 3 corners given, then outputs c, a, b / b, a, d (the strip of the
// geometry shader: d mirrors c, the corner opposite the longest edge, across the a-b diagonal).
void main() {
    uint prim = uint(gl_VertexIndex) / 6u, k = uint(gl_VertexIndex) % 6u;
    vec4 P[3]; vec4 I[3][16];
    for (int j = 0; j < 3; j++) { runVertex(prim * 3u + uint(j)); P[j] = hostPos(); for (int q = 0; q < 16; q++) I[j][q] = oInterp[q]; }
    vec2 p0 = P[0].xy / P[0].w, p1 = P[1].xy / P[1].w, p2 = P[2].xy / P[2].w;
    float d01 = distance(p0, p1), d12 = distance(p1, p2), d20 = distance(p2, p0);
    int c, a, b;
    if (d01 >= d12 && d01 >= d20) { c = 2; a = 0; b = 1; }
    else if (d12 >= d01 && d12 >= d20) { c = 0; a = 1; b = 2; }
    else { c = 1; a = 2; b = 0; }
    int sel = k == 0u ? c : (k == 1u || k == 4u) ? a : b;
    if (k == 5u) {
        gl_Position = P[a] + P[b] - P[c];
        for (int q = 0; q < 16; q++) oInterp[q] = I[a][q] + I[b][q] - I[c][q];
    } else {
        gl_Position = P[sel];
        for (int q = 0; q < 16; q++) oInterp[q] = I[sel][q];
    }
    gl_PointSize = 1.0;
}
#elif defined(PRIM_QUAD)
// No geometry shaders: a quad list as 6 host vertices per quad (0, 1, 3 / 3, 1, 2 - the strip 0, 1, 3, 2)
void main() {
    uint quad = uint(gl_VertexIndex) / 6u, k = uint(gl_VertexIndex) % 6u;
    const uint corner[6] = uint[6](0u, 1u, 3u, 3u, 1u, 2u);
    runVertex(quad * 4u + corner[k]);
    gl_Position = hostPos();
    gl_PointSize = 1.0;
}
#else
void main() {
    runVertex(uint(gl_VertexIndex));
    gl_Position = hostPos();
    gl_PointSize = 1.0;
}
#endif
)";
    }
    else
    {
#ifdef __APPLE__
        // MoltenVK drops the outputs the render pass has no attachment for; for an output array it leaves the
        // later elements without a [[color(n)]] attribute and the Metal compiler rejects the shader: separate
        // outputs, filled from a private array at the end of main
        io = "layout(location = 0) in vec4 iInterp[16];\n"
             "layout(location = 0) out vec4 oC0;\n"
             "layout(location = 1) out vec4 oC1;\n"
             "layout(location = 2) out vec4 oC2;\n"
             "layout(location = 3) out vec4 oC3;\n"
             "vec4 oC[4];\n"
             "float oDepthV = 0.0;\n"
             "vec4 oDepth = vec4(0.0);\n";
#else
        io = "layout(location = 0) in vec4 iInterp[16];\n"
             "layout(location = 0) out vec4 oC[4];\n"
             "float oDepthV = 0.0;\n"
             "vec4 oDepth = vec4(0.0);\n";
#endif
        // param_gen register (psInfo.x) selected with constant indices only
        std::string paramGen;
        for (uint32_t i = 0; i < 16; i++)
            paramGen += Fmt("    r[%u] = psInfo.x == %uu ? pg : r[%u];\n", i, i, i);   // (selects, not 16 branches)
        mainFn = std::string(R"(
void main() {
PS_SETUP    // host sample grid: MSAA (x, y) and the resolution scale; pg is the guest pixel position
    vec2 ss = vec2(float(max(psInfo.w & 15u, 1u)), float(max((psInfo.w >> 4) & 15u, 1u)));
    float rs = float(max((psInfo.w >> 8) & 255u, 1u)) / 60.0;   // resolution scale (x60 encoded: 0.25x, 0.35x, 2/3, 1.5x)
    vec4 pg = vec4((floor(gl_FragCoord.xy / ss) + 0.5) / rs, 0.0, gl_FrontFacing ? 0.0 : 1.0);
)") + paramGen + R"(    oC[0] = vec4(0.0); oC[1] = vec4(0.0); oC[2] = vec4(0.0); oC[3] = vec4(0.0);
    xmain();
    // Alpha test (RB_COLORCONTROL): psInfo.y = enable(8) | func, psInfo.z = reference (float bits)
    if ((psInfo.y & 8u) != 0u) {
        float a = oC[0].a, ref = uintBitsToFloat(psInfo.z);
        uint fn = psInfo.y & 7u;
        bool pass = fn == 0u ? false : fn == 1u ? a < ref : fn == 2u ? a == ref : fn == 3u ? a <= ref :
                    fn == 4u ? a > ref : fn == 5u ? a != ref : fn == 6u ? a >= ref : true;
        if (!pass) discard;
    }
)" +
#ifdef __APPLE__
            std::string("    oC0 = oC[0]; oC1 = oC[1]; oC2 = oC[2]; oC3 = oC[3];\n") +
#endif
            std::string(t.result.writesDepth ? "    gl_FragDepth = oDepth.x;\n" : "") + "}\n";
    }

    // The register file is set up with CONSTANT indices only (a loop with a dynamic index makes r[] a real array in memory for the driver's compiler - every
    // register access a load / store - while constant indices let spirv-opt turn each register into plain SSA values)
    {
        std::string zeroTemps, zeroInterp, psSetup;
        for (uint32_t k = 0; k < numTemps; k++) zeroTemps += Fmt("    r[%u] = vec4(0.0);\n", k);
        for (uint32_t k = 0; k < 16; k++) zeroInterp += Fmt("    oInterp[%u] = vec4(0.0);\n", k);
        for (uint32_t k = 16; k < numTemps; k++) psSetup += Fmt("    r[%u] = vec4(0.0);\n", k);
        for (uint32_t k = 0; k < 16; k++) psSetup += Fmt("    r[%u] = iInterp[%u];\n", k, k);
        auto rep = [&](const char* key, const std::string& val) { for (size_t q; (q = mainFn.find(key)) != std::string::npos;) mainFn.replace(q, strlen(key), val); };
        rep("ZERO_TEMPS", zeroTemps);
        rep("ZERO_INTERP", zeroInterp);
        rep("PS_SETUP", psSetup);
    }
    for (size_t p; (p = mainFn.find("NUM_TEMPS")) != std::string::npos;) mainFn.replace(p, 9, std::to_string(numTemps));
    t.result.constChunks = t.relativeConsts ? ~0ull : t.constChunks;
    t.result.fetchVec4 = t.fetchVec4;
    for (uint32_t p = 0; p < 96; p++) if (t.result.vfFlags[p] & 1) t.result.vfUsed[t.result.vfUsedCount++] = uint8_t(p);
    t.result.glsl = head + io + t.vfSpec + t.out + mainFn;
    if (!t.result.error.empty()) return t.result;
    std::string err;
    if (!CompileGlsl(pixel, t.result.glsl, t.result.spirv, err)) t.result.error = err;
    else if (!pixel && ShaderTranslatorPrimEmu())
    {
        // no geometry shaders on this GPU: the rect list / quad list variants of the vertex shader
        for (int v = 0; v < 2 && t.result.error.empty(); v++)
        {
            std::string g = t.result.glsl;
            g.insert(g.find('\n') + 1, v == 0 ? "#define PRIM_RECT 1\n" : "#define PRIM_QUAD 1\n");
            if (!CompileGlsl(false, g, v == 0 ? t.result.spirvRect : t.result.spirvQuad, err)) t.result.error = err;
        }
    }
    if (!pixel && t.result.memexports && !s_vsStores && t.result.error.empty())
    {
        // the compute variant: stores kept (the vertex-stage replacement above undone), writable memory
        std::string g = t.result.glsl;
        const std::string dropped = "if (n == 0u) return;", kept = "for (uint i = 0u; i < n; i++) mem[(addr + i) & 0x7FFFFFFu] = mxSwap(w[i], endian);";
        if (size_t p = g.find(dropped); p != std::string::npos) g.replace(p, dropped.size(), kept);
        if (size_t p = g.find("readonly buffer GuestMemory"); p != std::string::npos) g.replace(p, 9, "");
        g.insert(g.find('\n') + 1, "#define MX_COMPUTE 1\n");
        if (!CompileGlslStage(3, g, t.result.spirvMx, err)) t.result.error = "memexport compute: " + err;
    }
    return t.result;
}

// Light shaders (video options "Shaders: Livianos", or BO3_SHADER_LITE=1/0): set before the first
// shader is translated (it is part of the disk cache's identity).
static int s_lite = -1;
void ShaderTranslatorSetLite(bool on) { if (s_lite < 0) s_lite = on ? 1 : 0; }
static bool s_primEmu = false;
void ShaderTranslatorSetPrimEmu(bool on) { s_primEmu = on; }
bool ShaderTranslatorPrimEmu() { return s_primEmu; }
bool ShaderTranslatorLite()
{
    if (const char* e = getenv("BO3_SHADER_LITE")) return *e == '1';
    return s_lite == 1;
}
static std::string spvOptTag()
{
#ifdef BO3_HAVE_SPIRV_OPT
    const char* m = getenv("BO3_SPIRV_OPT");
    return std::string(" spvopt-") + (m ? m : "perf");   // (the translated SPIR-V goes through spirv-opt: part of the cache's identity)
#else
    return std::string();
#endif
}
const char* ShaderTranslatorBuildId()
{
    static std::string id = std::string(__DATE__ " " __TIME__) + (getenv("BO3_NO_FETCH_OFFSETS") ? " no-offsets" : "") + (ShaderTranslatorLite() ? " lite" : "") + (getenv("BO3_XMUL_EXACT") ? " xmulx" : "") + spvOptTag() + (s_primEmu ? " primemu" : "") +
                            " vk1." + std::to_string(s_vkMinor) + (s_floatControls ? "" : " nofc") + (s_finitePos ? " fin" : "") + (s_memTexels ? " tex" : "") + (getenv("BO3_VFETCH_GENERIC") ? "" : " vfs");
    return id.c_str();
}
