#pragma once
#include <KV.hpp>
#include <Memtable.hpp>

namespace lsm {

class myKV : public KV {
public:
    Status Put(std::string_view key, std::string_view value) override;
    Status Delete(std::string_view key) override;
    Status Write(const OpBatch& batch) override;
    Status Get(std::string_view key, std::optional<std::string>* value, const Snapshot* snapshot = nullptr) override;

    std::unique_ptr<const Snapshot> GetSnapshot() override;
    std::unique_ptr<Iterator> NewIterator(const Snapshot* snapshot = nullptr) override;

private:
    Memtable _mem;
};

}
