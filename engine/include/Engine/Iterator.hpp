#pragma once
#include <string_view>
#include <Util/Status.hpp>

namespace lsm {

class Iterator { //new iter is not positioned, init with seek
public:
    virtual ~Iterator() = default;

    virtual void SeekToFirst() = 0;
    virtual void Seek(std::string_view target) = 0;
    virtual bool Valid() const = 0;
    virtual void Next() = 0;

    // if valid. views hold till next call
    virtual std::string_view key() const = 0;
    virtual std::string_view value() const = 0;

    virtual Status status() const = 0;

protected:
    Iterator() = default;
    Iterator(const Iterator&) = delete;
    Iterator& operator=(const Iterator&) = delete;
};

}
