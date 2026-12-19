#include <Engine/ReferenceKV.hpp>
#include <algorithm>
#include <iterator>
#include <string>

namespace lsm {
    void refLSM::putInner(std::string_view key, std::string_view value, bool del){
        SeqNum cur = ++this->_seqNum;
        map[std::string(key)].push_back({cur, std::string(value), del});
    }

    Status refLSM::Put(std::string_view key, std::string_view value){
        std::lock_guard guard(lock);
        putInner(key, value, false);
        return Status::OK();
    }

    Status refLSM::Delete(std::string_view key){
        std::lock_guard guard(lock);
        putInner(key, {}, true);
        return Status::OK();
    }

    Status refLSM::Get(std::string_view key, std::optional<std::string>* value, const Snapshot* snapshot){
        std::lock_guard guard(lock);
        auto it = map.find(key);
        if (it == map.end()){
            value->reset();
            return Status::OK();
        }

        //item is in
        SeqNum read_seq = snapshot ? snapshot->seq() : _seqNum;
        const auto& versions = it->second;
        auto newer = std::upper_bound(versions.begin(), versions.end(), read_seq,
            [](SeqNum seq, const InnerValue& v){
                return seq < v.seq;
            });
        if (newer == versions.begin() || std::prev(newer)->del)
            value->reset();  
        else
            *value = std::prev(newer)->val;
        return Status::OK();
    }

    Status refLSM::Write(const OpBatch& batch){
        // check errors
        // One lock for the whole batch: readers see all of it or none of it.
        std::lock_guard guard(lock);
        for(auto& i : batch._batch){
            putInner(i.key, i.val, i._op == OpBatch::Operation::DELETE );
        }
        return Status::OK();
    }

    Snapshot* refLSM::snapshot(){
        std::lock_guard guard(lock);
        return new refSnap(_seqNum);
    }

    Status refLSM::releaseSnapshot(Snapshot* snap){
        delete static_cast<refSnap*>(snap);
        return Status::OK();
    }
}
