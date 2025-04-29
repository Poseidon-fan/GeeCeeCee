#include "frontend/lexer.hpp"
#include "log.hpp"

int main() {
    std::string s = "6.02e23";
    auto tmp = frontend::token_matcher::match_one_token(s);
    if (tmp.has_value()) {
        auto [len, token_type] = tmp.value();
        logger::INFO("match token: ", len, ", ", token_type);
    } else {
        logger::ERROR("match failed");
    }
    return 0;
}