#pragma once
#include <cstdint>

namespace lsm {

using SeqNum = uint64_t;

// type of action
enum class Type : uint8_t { PUT = 0, DELETE = 1 };

}
