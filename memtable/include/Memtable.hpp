#pragma once

#include <memory>
namespace lsm {

// Public memtable module. SkipList is private to it, so this header

class SkipList;

class Memtable {
public:
    Memtable();
    ~Memtable();
private:
    std::unique_ptr<SkipList> _list;
};

}
