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
            bool del;
        };

        public:
            Status Put(std::string_view key, std::string_view value) override;
            Status Delete(std::string_view key) override;
            Status Write(const OpBatch& batch) override;
            // Default arguments bind to the static type, so repeat the base's default here.
            Status Get(std::string_view key, std::optional<std::string>* value, const Snapshot* snapshot = nullptr) override;

            Snapshot * snapshot() override;
            Status releaseSnapshot(Snapshot *) override;
        private:
            std::map<std::string, std::vector<InnerValue>, std::less<>> map;
            SeqNum _seqNum=0;
            std::mutex lock;

            //helpers
            void putInner(std::string_view key, std::string_view value, bool del);
    };


    class refSnap final : public Snapshot{
    friend refLSM;
        explicit refSnap(SeqNum seq): _seq(seq) {}
        SeqNum seq() const override { return _seq; }
        private:
            SeqNum _seq = 0;
    };
}
