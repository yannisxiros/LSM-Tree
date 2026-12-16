#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace  lsm {

struct Status{ //no exceptions in this house
    enum class Code {OK, ERROR, INVALID};
    Code code = Code::OK;
    std::string str;

    static Status OK() { return {}; };
} ;

class KV {
 public:
  virtual ~KV() = default;
  virtual Status Put(std::string_view key, std::string_view value) = 0;
  virtual Status Delete(std::string_view key) = 0;
  virtual Status Get(std::string_view key, std::optional<std::string>* value) = 0;
};

}
