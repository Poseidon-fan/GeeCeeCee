#include "rv_instruction.hpp"

#include <sstream>

#include "rv_operand.hpp"

namespace backend::riscv {

const std::unordered_map<RVInstType, std::string> RV_INST_TO_STR = {
    {RVInstType::ADD, "add"},
    {RVInstType::SUB, "sub"},
    {RVInstType::SLL, "sll"},
    {RVInstType::SLT, "slt"},
    {RVInstType::SLTU, "sltu"},
    {RVInstType::XOR, "xor"},
    {RVInstType::SRL, "srl"},
    {RVInstType::SRA, "sra"},
    {RVInstType::OR, "or"},
    {RVInstType::AND, "and"},
    {RVInstType::ADDW, "addw"},
    {RVInstType::SUBW, "subw"},
    {RVInstType::SLLW, "sllw"},
    {RVInstType::SRLW, "srlw"},
    {RVInstType::SRAW, "sraw"},
    {RVInstType::MUL, "mul"},
    {RVInstType::MULH, "mulh"},
    {RVInstType::MULW, "mulw"},
    {RVInstType::DIV, "div"},
    {RVInstType::DIVW, "divw"},
    {RVInstType::REM, "rem"},
    {RVInstType::REMW, "remw"},
    {RVInstType::ADDI, "addi"},
    {RVInstType::SLTI, "slti"},
    {RVInstType::SLTIU, "sltiu"},
    {RVInstType::XORI, "xori"},
    {RVInstType::ORI, "ori"},
    {RVInstType::ANDI, "andi"},
    {RVInstType::SLLI, "slli"},
    {RVInstType::SRLI, "srli"},
    {RVInstType::SRAI, "srai"},
    {RVInstType::ADDIW, "addiw"},
    {RVInstType::SLLIW, "slliw"},
    {RVInstType::SRAIW, "sraiw"},
    {RVInstType::SRLIW, "srliw"},
    {RVInstType::LW, "lw"},
    {RVInstType::LH, "lh"},
    {RVInstType::LB, "lb"},
    {RVInstType::LHU, "lhu"},
    {RVInstType::LBU, "lbu"},
    {RVInstType::LD, "ld"},
    {RVInstType::JALR, "jalr"},
    {RVInstType::LI, "li"},
    {RVInstType::MV, "mv"},
    {RVInstType::SEXT_W, "sext.w"},
    {RVInstType::SW, "sw"},
    {RVInstType::SH, "sh"},
    {RVInstType::SB, "sb"},
    {RVInstType::SD, "sd"},
    {RVInstType::FSW, "fsw"},
    {RVInstType::FSD, "fsd"},
    {RVInstType::BEQ, "beq"},
    {RVInstType::BNE, "bne"},
    {RVInstType::BLT, "blt"},
    {RVInstType::BGE, "bge"},
    {RVInstType::BLTU, "bltu"},
    {RVInstType::BGEU, "bgeu"},
    {RVInstType::LUI, "lui"},
    {RVInstType::AUIPC, "auipc"},
    {RVInstType::JAL, "jal"},
    {RVInstType::J, "j"},
    {RVInstType::JR, "jr"},
    {RVInstType::RET, "ret"},
    {RVInstType::FADD, "fadd.s"},
    {RVInstType::FSUB, "fsub.s"},
    {RVInstType::FMUL, "fmul.s"},
    {RVInstType::FDIV, "fdiv.s"},
    {RVInstType::FEQ, "feq.s"},
    {RVInstType::FLT, "flt.s"},
    {RVInstType::FLE, "fle.s"},
    {RVInstType::FMV_S, "fmv.s"},
    {RVInstType::FCVT_S_W, "fcvt.s.w"},
    {RVInstType::FCVT_W_S, "fcvt.w.s"},
    {RVInstType::FLW, "flw"},
    {RVInstType::FLD, "fld"},
    {RVInstType::EPILOGUE, "epilogue"},
};

std::string RVInstruction::to_string() const {
    std::stringstream ss;
    ss << "\t" << RV_INST_TO_STR.at(type);
    if (operands.empty()) {
        return ss.str();
    }
    ss << " ";

    auto op_str = [this](int i) { return operands[i]->to_string(); };

    switch (type) {
        // R-type: op rd, rs1, rs2
        case RVInstType::ADD:
        case RVInstType::SUB:
        case RVInstType::SLL:
        case RVInstType::SLT:
        case RVInstType::SLTU:
        case RVInstType::XOR:
        case RVInstType::SRL:
        case RVInstType::SRA:
        case RVInstType::OR:
        case RVInstType::AND:
        case RVInstType::ADDW:
        case RVInstType::SUBW:
        case RVInstType::SLLW:
        case RVInstType::SRLW:
        case RVInstType::SRAW:
        case RVInstType::MUL:
        case RVInstType::MULH:
        case RVInstType::MULW:
        case RVInstType::DIV:
        case RVInstType::DIVW:
        case RVInstType::REM:
        case RVInstType::REMW:
        // I-type (ALU): op rd, rs1, imm
        case RVInstType::ADDI:
        case RVInstType::SLTI:
        case RVInstType::SLTIU:
        case RVInstType::XORI:
        case RVInstType::ORI:
        case RVInstType::ANDI:
        case RVInstType::SLLI:
        case RVInstType::SRLI:
        case RVInstType::SRAI:
        case RVInstType::ADDIW:
        case RVInstType::SLLIW:
        case RVInstType::SRAIW:
        case RVInstType::SRLIW:
        // JALR: jalr rd, rs1, imm
        case RVInstType::JALR:
            ss << op_str(0) << ", " << op_str(1) << ", " << op_str(2);
            break;

        // Load: lw rd, offset(rs1) -> create(rd, rs1, offset)
        case RVInstType::LW:
        case RVInstType::LH:
        case RVInstType::LB:
        case RVInstType::LHU:
        case RVInstType::LBU:
        case RVInstType::LD:
        case RVInstType::FLW:
        case RVInstType::FLD:
            ss << op_str(0) << ", " << op_str(2) << "(" << op_str(1) << ")";
            break;

        // Store: sw rs2, offset(rs1) -> create(rs1, rs2, offset)
        case RVInstType::SW:
        case RVInstType::SH:
        case RVInstType::SB:
        case RVInstType::SD:
        case RVInstType::FSW:
        case RVInstType::FSD:
            ss << op_str(1) << ", " << op_str(2) << "(" << op_str(0) << ")";
            break;

        // B-type: beq rs1, rs2, offset
        case RVInstType::BEQ:
        case RVInstType::BNE:
        case RVInstType::BLT:
        case RVInstType::BGE:
        case RVInstType::BLTU:
        case RVInstType::BGEU:
            ss << op_str(0) << ", " << op_str(1) << ", " << op_str(2);
            break;

        // U-type: lui rd, imm
        case RVInstType::LUI:
        case RVInstType::AUIPC:
        // JAL: jal rd, offset
        case RVInstType::JAL:
        // LI, MV, SEXT.W
        case RVInstType::LI:
        case RVInstType::MV:
        case RVInstType::SEXT_W:
            ss << op_str(0) << ", " << op_str(1);
            break;

        // J, JR
        case RVInstType::J:
        case RVInstType::JR:
            ss << op_str(0);
            break;

        // RET (no operands)
        case RVInstType::RET:
            // RET has no operands, just the instruction name
            break;

        // EPILOGUE (no operands)
        case RVInstType::EPILOGUE:
            // EPILOGUE has no operands, just the instruction name
            break;

        // FP
        case RVInstType::FADD:
        case RVInstType::FSUB:
        case RVInstType::FMUL:
        case RVInstType::FDIV:
        case RVInstType::FEQ:
        case RVInstType::FLT:
        case RVInstType::FLE:
            ss << op_str(0) << ", " << op_str(1) << ", " << op_str(2);
            break;
        case RVInstType::FMV_S:
        case RVInstType::FCVT_S_W:
            ss << op_str(0) << ", " << op_str(1);
            break;
    }
    return ss.str();
}

RVReg* RVInstruction::get_def() const {
    switch (type) {
        case RVInstType::ADD:
        case RVInstType::SUB:
        case RVInstType::SLL:
        case RVInstType::SLT:
        case RVInstType::SLTU:
        case RVInstType::XOR:
        case RVInstType::SRL:
        case RVInstType::SRA:
        case RVInstType::OR:
        case RVInstType::AND:
        case RVInstType::ADDW:
        case RVInstType::SUBW:
        case RVInstType::SLLW:
        case RVInstType::SRLW:
        case RVInstType::SRAW:
        case RVInstType::MUL:
        case RVInstType::MULH:
        case RVInstType::MULW:
        case RVInstType::DIV:
        case RVInstType::DIVW:
        case RVInstType::REM:
        case RVInstType::REMW:
        case RVInstType::ADDI:
        case RVInstType::SLTI:
        case RVInstType::SLTIU:
        case RVInstType::XORI:
        case RVInstType::ORI:
        case RVInstType::ANDI:
        case RVInstType::SLLI:
        case RVInstType::SRLI:
        case RVInstType::SRAI:
        case RVInstType::ADDIW:
        case RVInstType::SLLIW:
        case RVInstType::SRAIW:
        case RVInstType::SRLIW:
        case RVInstType::LW:
        case RVInstType::LH:
        case RVInstType::LB:
        case RVInstType::LHU:
        case RVInstType::LBU:
        case RVInstType::LD:
        case RVInstType::FLW:
        case RVInstType::FLD:
        case RVInstType::JALR:
        case RVInstType::LUI:
        case RVInstType::AUIPC:
        case RVInstType::JAL:
        case RVInstType::LI:
        case RVInstType::MV:
        case RVInstType::SEXT_W:
        case RVInstType::FADD:
        case RVInstType::FSUB:
        case RVInstType::FMUL:
        case RVInstType::FDIV:
        case RVInstType::FEQ:
        case RVInstType::FLT:
        case RVInstType::FLE:
        case RVInstType::FMV_S:
        case RVInstType::FCVT_S_W:
            if (!operands.empty() && operands[0]) {
                if (auto* rv_reg = dynamic_cast<RVReg*>(operands[0])) {
                    return rv_reg;  // 是 RVReg*，返回它
                }
            }
            return nullptr;
        default:
            return nullptr;
    }
}

void RVInstruction::replace_def(RVOperand* new_def) {
    auto old_def = get_def();
    if (!old_def) return;

    for (auto &op : operands) {
        if (op == old_def) {
            op = new_def;
            break;
        }
    }
    // 只有当新旧def都是RVRegister时才维护use-def链
    auto old_reg = dynamic_cast<RVPhyReg*>(old_def);
    auto new_reg = dynamic_cast<RVPhyReg*>(new_def);
    // 这里 use-def 链维护需要你在RVRegister实现裸指针版本
    // if (old_reg && new_reg) {
    //     old_reg->remove_use(this);
    //     new_reg->add_use(this);
    // }
}

void RVInstruction::replace_use(RVPhyReg* old_use, RVPhyReg* new_use) {
    auto current_uses = get_operands();
    bool found = false;
    for (const auto &use : current_uses) {
        if (use == old_use) {
            found = true;
            break;
        }
    }
    if (!found) return;

    for (auto &op : operands) {
        if (op == old_use) {
            op = new_use;
        }
    }
    // use-def 链维护同理
}

void RVInstruction::replace_operands(RVOperand* old_op, RVOperand* new_op) {
    // old_op->remove_use(this);
    // new_op->add_use(this);
    for (auto &op : operands) {
        if (op == old_op) {
            op = new_op;
        }
    }
}

RVInstruction::~RVInstruction() {
    for (auto &op : operands) {
        if (op) {
            // op->remove_use(this);
            delete op;
        }
    }
    operands.clear();
}

}  // namespace backend::riscv
