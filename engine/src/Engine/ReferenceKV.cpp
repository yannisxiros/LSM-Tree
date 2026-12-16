#include <Engine/ReferenceKV.hpp>

namespace lsm {
    Status refLSM::Put(std::string_view key, std::string_view value){
        std::lock_guard guard(lock);
        map.insert_or_assign(std::string(key), std::string(value));
        return Status::OK();
    }

    Status refLSM::Delete(std::string_view key){
        std::lock_guard guard(lock);
        map.erase(std::string(key));
        return Status::OK();
    }

    Status refLSM::Get(std::string_view key, std::optional<std::string>* value){
        std::lock_guard guard(lock);
        if (auto it = map.find(std::string(key)); it != map.end())
            *value = it->second;
        else
            value->reset();
        return Status::OK();
    }

    Status refLSM::Write(const OpBatch& batch){
        // check errors
        // One lock for the whole batch: readers see all of it or none of it.
        // Put/Delete would re-lock the non-recursive mutex, so touch the map directly.
        std::lock_guard guard(lock);
        for(auto& i : batch._batch){
            if(i._op == OpBatch::Operation::PUT) {
                map.insert_or_assign(i.key, i.val);
            }
            else if(i._op == OpBatch::Operation::DELETE){
                map.erase(i.key);
            }
        }
        return Status::OK();
    }
}
