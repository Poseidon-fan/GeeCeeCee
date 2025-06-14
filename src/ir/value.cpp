#include "value.hpp"
namespace ir {
int Value::generate_id() {
    static int cnt = 0;
    return cnt++;
}
}  // namespace ir