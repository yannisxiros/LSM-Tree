#include <Engine/ReferenceKV.hpp>
#include <algorithm>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace lsm {
    class refLSM::Iter final : public Iterator {
    public:
        Iter(refLSM& store, SeqNum read_seq) : _store(store), _readSeq(read_seq) {}
        void SeekToFirst() override {
            std::lock_guard guard(_store.lock);
            _it = _store.map.begin();
            skipInvisible();
        }

        void Seek(std::string_view target) override {
            std::lock_guard guard(_store.lock);
            _it = _store.map.lower_bound(target);
            skipInvisible();
        }

        void Next() override {
            std::lock_guard guard(_store.lock);
            ++_it;
            skipInvisible();
        }

        bool Valid() const override { return _valid; }
        std::string_view key() const override { return _it->first; }
        std::string_view value() const override { return _value; }
        Status status() const override { return Status::OK(); }  // always sunny in ref

    private:
        // Caller holds the store's lock. Advances to first valid key 
        void skipInvisible() {
            for (; _it != _store.map.end(); ++_it) {
                if (const InnerValue* v = getValue(_it->second, _readSeq)) {
                    _value = v->val;
                    _valid = true;
                    return;
                }
            }
            _valid = false;
            _value.clear();
        }

        refLSM& _store;
        const SeqNum _readSeq;
        Map::const_iterator _it;
        std::string _value;
        bool _valid = false;
    };

    const refLSM::InnerValue* refLSM::getValue(const std::vector<InnerValue>& versions, SeqNum read_seq){
        auto newer = std::upper_bound(versions.begin(), versions.end(), read_seq,
            [](SeqNum seq, const InnerValue& v){
                return seq < v.seq;
            });
        if (newer == versions.begin() || std::prev(newer)->type == Type::DELETE)
            return nullptr;
        return &*std::prev(newer);
    }

    void refLSM::putInner(std::string_view key, std::string_view value, Type type){
        SeqNum cur = ++this->_seqNum;
        map[std::string(key)].push_back({cur, std::string(value), type});
    }

    Status refLSM::Put(std::string_view key, std::string_view value){
        std::lock_guard guard(lock);
        putInner(key, value, Type::PUT);
        return Status::OK();
    }

    Status refLSM::Delete(std::string_view key){
        std::lock_guard guard(lock);
        putInner(key, {}, Type::DELETE);
        return Status::OK();
    }

    Status refLSM::Get(std::string_view key, std::optional<std::string>* value, const Snapshot* snapshot){
        std::lock_guard guard(lock);
        SeqNum read_seq = snapshot ? snapshot->seq() : _seqNum;
        auto it = map.find(key);
        const InnerValue* v = it == map.end() ? nullptr : getValue(it->second, read_seq);
        if (v)
            *value = v->val;
        else
            value->reset();
        return Status::OK();
    }

    Status refLSM::Write(const OpBatch& batch){
        // check errors
        // One lock for the whole batch: readers see all of it or none of it.
        std::lock_guard guard(lock);
        for(auto& i : batch._batch){
            putInner(i.key, i.val, i._op);
        }
        return Status::OK();
    }

    std::unique_ptr<const Snapshot> refLSM::GetSnapshot(){
        std::lock_guard guard(lock);
        // Not make_unique: refSnap's constructor is private to refLSM.
        return std::unique_ptr<const Snapshot>(new refSnap(_seqNum));
    }

    // The read seq is fixed here, at creation; later writes are invisible to the iterator.
    std::unique_ptr<Iterator> refLSM::NewIterator(const Snapshot* snapshot){
        std::lock_guard guard(lock);
        SeqNum read_seq = snapshot ? snapshot->seq() : _seqNum;
        return std::make_unique<Iter>(*this, read_seq);
    }
}
