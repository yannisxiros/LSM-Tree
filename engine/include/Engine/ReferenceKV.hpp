#pragma once
#include <cstdint>
#include <mutex>
#include <map>
#include <Engine/KV.hpp>
#include <vector>

namespace lsm {
    class refLSM : public KV{
        struct InnerValue{
            SeqNum seq;
            std::string val;
            Type type;
        };

        public:
            Status Put(std::string_view key, std::string_view value) override;
            Status Delete(std::string_view key) override;
            Status Write(const OpBatch& batch) override;
            // Default arguments bind to the static type, so repeat the base's default here.
            Status Get(std::string_view key, std::optional<std::string>* value, const Snapshot* snapshot = nullptr) override;

            std::unique_ptr<const Snapshot> GetSnapshot() override;
            std::unique_ptr<Iterator> NewIterator(const Snapshot* snapshot = nullptr) override;
        private:
            class Iter;  // lazy cursor over `map`; defined in ReferenceKV.cpp

            using Map = std::map<std::string, std::vector<InnerValue>, std::less<>>;
            Map map;
            SeqNum _seqNum=0;
            std::mutex lock;

            //helpers
            void putInner(std::string_view key, std::string_view value, Type type);
            // The version a read at read_seq sees: the newest with seq <= read_seq.
            // nullptr if the key had no version yet at read_seq, or that version is a delete.
            static const InnerValue* getValue(const std::vector<InnerValue>& versions, SeqNum read_seq);
    };


    //ref keeps everything
    class refSnap final : public Snapshot{
    friend refLSM;
        explicit refSnap(SeqNum seq): _seq(seq) {}
        SeqNum seq() const override { return _seq; }
        private:
            SeqNum _seq = 0;
    };
}
