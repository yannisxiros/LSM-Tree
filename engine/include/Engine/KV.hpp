#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <Util/Status.hpp>

namespace  lsm {

using SeqNum = uint64_t;

// all or nothing semantics
struct OpBatch{
    enum class Operation {PUT, DELETE};
    struct Op {
        Operation _op;
        std::string key;
        std::string val;
    };
    std::vector<Op> _batch;

    void Put(std::string_view key, std::string_view value) {_batch.push_back({Operation::PUT, std::string(key), std::string(value)});}
    void Delete(std::string_view key) {_batch.push_back({Operation::DELETE, std::string(key), {}});}
};

class Snapshot{
public:
    virtual SeqNum seq() const = 0;

protected:
    Snapshot() = default;
    virtual ~Snapshot() = default; // deleted only via impl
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
  virtual Snapshot* snapshot() = 0;
  virtual Status releaseSnapshot(Snapshot*) = 0;
};

}
