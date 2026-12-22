#pragma once
#include <string>

namespace  lsm {

struct Status{
    enum class Code {OK, ERROR, INVALID};
    Code code = Code::OK;
    std::string str;

    static Status OK() { return {}; };
    static Status ERROR() { return {.code = Code::ERROR}; };
    static Status INVALID() { return {.code = Code::INVALID}; };
} ;

}
