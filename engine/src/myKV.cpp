#include <myKV.hpp>

// Stubs: every operation fails until the memtable can back it.
namespace lsm {

Status myKV::Put(std::string_view, std::string_view) { return Status::ERROR(); }

Status myKV::Delete(std::string_view) { return Status::ERROR(); }

Status myKV::Write(const OpBatch&) { return Status::ERROR(); }

Status myKV::Get(std::string_view, std::optional<std::string>* value, const Snapshot*)
{
    value->reset();
    return Status::ERROR();
}

std::unique_ptr<const Snapshot> myKV::GetSnapshot() { return nullptr; }

std::unique_ptr<Iterator> myKV::NewIterator(const Snapshot*) { return nullptr; }

}
