#include "rv_instruction.hpp"

namespace backend::riscv {

// 指令类型到字符串的映射
const std::unordered_map<RVInstType, std::string> RV_INST_TO_STR = {
    // R-type
    {RVInstType::ADD, "add"}, {RVInstType::SUB, "sub"}, {RVInstType::SLL, "sll"},
    {RVInstType::SLT, "slt"}, {RVInstType::SLTU, "sltu"}, {RVInstType::XOR, "xor"},
    {RVInstType::SRL, "srl"}, {RVInstType::SRA, "sra"}, {RVInstType::OR, "or"},
    {RVInstType::AND, "and"}, {RVInstType::ADDW, "addw"}, {RVInstType::SUBW, "subw"},
    {RVInstType::SLLW, "sllw"}, {RVInstType::SRLW, "srlw"}, {RVInstType::SRAW, "sraw"},
    {RVInstType::MUL, "mul"}, {RVInstType::MULH, "mulh"}, {RVInstType::MULW, "mulw"},
    {RVInstType::DIV, "div"}, {RVInstType::DIVW, "divw"}, {RVInstType::REM, "rem"},
    {RVInstType::REMW, "remw"},
    
    // I-type
    {RVInstType::ADDI, "addi"}, {RVInstType::SLTI, "slti"}, {RVInstType::SLTIU, "sltiu"},
    {RVInstType::XORI, "xori"}, {RVInstType::ORI, "ori"}, {RVInstType::ANDI, "andi"},
    {RVInstType::SLLI, "slli"}, {RVInstType::SRLI, "srli"}, {RVInstType::SRAI, "srai"},
    {RVInstType::ADDIW, "addiw"}, {RVInstType::SLLIW, "slliw"}, {RVInstType::SRAIW, "sraiw"},
    {RVInstType::SRLIW, "srliw"}, {RVInstType::LW, "lw"}, {RVInstType::LH, "lh"},
    {RVInstType::LB, "lb"}, {RVInstType::LHU, "lhu"}, {RVInstType::LBU, "lbu"},
    {RVInstType::LD, "ld"}, {RVInstType::JALR, "jalr"}, {RVInstType::LI, "li"},
    {RVInstType::MV, "mv"}, {RVInstType::SEXT_W, "sext.w"},
    
    // S-type
    {RVInstType::SW, "sw"}, {RVInstType::SH, "sh"}, {RVInstType::SB, "sb"},
    {RVInstType::SD, "sd"}, {RVInstType::FSW, "fsw"}, {RVInstType::FSD, "fsd"},
    
    // B-type
    {RVInstType::BEQ, "beq"}, {RVInstType::BNE, "bne"}, {RVInstType::BLT, "blt"},
    {RVInstType::BGE, "bge"}, {RVInstType::BLTU, "bltu"}, {RVInstType::BGEU, "bgeu"},
    
    // U-type
    {RVInstType::LUI, "lui"}, {RVInstType::AUIPC, "auipc"},
    
    // J-type
    {RVInstType::JAL, "jal"}, {RVInstType::J, "j"}, {RVInstType::JR, "jr"},
    
    // Floating-point
    {RVInstType::FADD, "fadd.s"}, {RVInstType::FSUB, "fsub.s"}, {RVInstType::FMUL, "fmul.s"},
    {RVInstType::FDIV, "fdiv.s"}, {RVInstType::FEQ, "feq.s"}, {RVInstType::FLT, "flt.s"},
    {RVInstType::FLE, "fle.s"}, {RVInstType::FMV_S, "fmv.s"}, {RVInstType::FCVT_S_W, "fcvt.s.w"},
    {RVInstType::FLW, "flw"}, {RVInstType::FLD, "fld"}
};

std::string RVInstruction::to_string() const {
    auto it = RV_INST_TO_STR.find(type);
    if (it == RV_INST_TO_STR.end()) {
        return "unknown";
    }
    
    std::string result = it->second;
    
    // 添加操作数
    for (size_t i = 0; i < operands.size(); ++i) {
        if (i == 0) {
            result += " ";
        } else {
            result += ", ";
        }
        
        // 特殊处理load/store指令的格式：offset(base)
        if ((type == RVInstType::LW || type == RVInstType::LH || type == RVInstType::LB ||
             type == RVInstType::LHU || type == RVInstType::LBU || type == RVInstType::LD ||
             type == RVInstType::FLW || type == RVInstType::FLD) && i == 1) {
            // load指令：rd, offset(rs1)
            result += operands[1]->to_string() + "(" + operands[2]->to_string() + ")";
            break;
        } else if ((type == RVInstType::SW || type == RVInstType::SH || type == RVInstType::SB ||
                    type == RVInstType::SD || type == RVInstType::FSW || type == RVInstType::FSD) && i == 1) {
            // store指令：rs2, offset(rs1)
            result += operands[1]->to_string() + "(" + operands[2]->to_string() + ")";
            break;
        } else {
            result += operands[i]->to_string();
        }
    }
    
    return result;
}

} // namespace backend::riscv 