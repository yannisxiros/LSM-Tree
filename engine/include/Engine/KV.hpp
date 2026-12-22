#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <Engine/Iterator.hpp>
#include <Util/Status.hpp>

namespace  lsm {

using SeqNum = uint64_t;

// type of action
enum class Type : uint8_t { PUT = 0, DELETE = 1 };

// all or nothing semantics
struct OpBatch{
    struct Op {
        Type _op;
        std::string key;
        std::string val;
    };
    std::vector<Op> _batch;

    void Put(std::string_view key, std::string_view value) {_batch.push_back({Type::PUT, std::string(key), std::string(value)});}
    void Delete(std::string_view key) {_batch.push_back({Type::DELETE, std::string(key), {}});}
};

class Snapshot{
public:
    virtual ~Snapshot() = default;
    virtual SeqNum seq() const = 0;

protected:
    Snapshot() = default;
    // the nasties:
    Snapshot(const Snapshot&) = delete;
    Snapshot& operator=(const Snapshot&) = delete;

};

class KV {
 public:
  virtual ~KV() = default;
  virtual Status Put(std::string_view key, std::string_view value) = 0;
  virtual Status Delete(std::string_view key) = 0;
  virtual Status Write(const OpBatch& batch) = 0;
  virtual Status Get(std::string_view key, std::optional<std::string>* value, const Snapshot* snapshot = nullptr) = 0;
  virtual std::unique_ptr<const Snapshot> GetSnapshot() = 0;
  virtual std::unique_ptr<Iterator> NewIterator(const Snapshot* snapshot = nullptr) = 0;
};

}
