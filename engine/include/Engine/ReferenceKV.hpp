#pragma once
#include <mutex>
#include <map>
#include <Engine/KV.hpp>

namespace lsm {
    class refLSM : public KV{
        public:
            Status Put(std::string_view key, std::string_view value) override;
            Status Delete(std::string_view key) override;
            Status Write(const OpBatch& batch) override;
            Status Get(std::string_view key, std::optional<std::string>* value) override;
        private:
            std::map<std::string, std::string> map;
            std::mutex lock;
    };
}
