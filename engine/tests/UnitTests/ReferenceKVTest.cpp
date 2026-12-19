#include <gtest/gtest.h>

#include <Reference/ReferenceKV.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace lsm {
namespace {

using Entries = std::vector<std::pair<std::string, std::string>>;

class ReferenceKVTest : public ::testing::Test {
 protected:
    std::optional<std::string> Get(std::string_view key, const Snapshot* snapshot = nullptr)
    {
        std::optional<std::string> value = "stale";  // Get must reset it
        EXPECT_TRUE(kv_.Get(key, &value, snapshot).ok());
        return value;
    }

    SeqNum CurrentSeq()
    {
        const Snapshot* s = kv_.GetSnapshot();
        SeqNum seq = s->seq();
        kv_.ReleaseSnapshot(s);
        return seq;
    }

    static Entries Drain(Iterator& it)
    {
        Entries out;
        for (; it.Valid(); it.Next())
            out.emplace_back(it.key(), it.value());
        return out;
    }

    Entries Scan(const Snapshot* snapshot = nullptr)
    {
        auto it = kv_.NewIterator(snapshot);
        it->SeekToFirst();
        return Drain(*it);
    }

    ReferenceKV kv_;
};

TEST_F(ReferenceKVTest, BasicPutGet)
{
    ASSERT_TRUE(kv_.Put("a", "1").ok());
    EXPECT_EQ(Get("a"), "1");
    EXPECT_FALSE(Get("absent").has_value());
}

TEST_F(ReferenceKVTest, Overwrite)
{
    kv_.Put("a", "1");
    kv_.Put("a", "2");
    EXPECT_EQ(Get("a"), "2");
}

TEST_F(ReferenceKVTest, Delete)
{
    kv_.Put("a", "1");
    ASSERT_TRUE(kv_.Delete("a").ok());
    EXPECT_FALSE(Get("a").has_value());

    EXPECT_TRUE(kv_.Delete("never-inserted").ok());
    EXPECT_FALSE(Get("never-inserted").has_value());
}

TEST_F(ReferenceKVTest, ReinsertAfterDelete)
{
    kv_.Put("a", "1");
    kv_.Delete("a");
    kv_.Put("a", "3");
    EXPECT_EQ(Get("a"), "3");
}

TEST_F(ReferenceKVTest, BatchAppliesOpsInOrder)
{
    WriteBatch put_then_delete;
    put_then_delete.Put("a", "1");
    put_then_delete.Delete("a");
    ASSERT_TRUE(kv_.Write(put_then_delete).ok());
    EXPECT_FALSE(Get("a").has_value());

    WriteBatch delete_then_put;
    delete_then_put.Delete("b");
    delete_then_put.Put("b", "2");
    ASSERT_TRUE(kv_.Write(delete_then_put).ok());
    EXPECT_EQ(Get("b"), "2");

    WriteBatch put_twice;
    put_twice.Put("c", "1");
    put_twice.Put("c", "2");
    ASSERT_TRUE(kv_.Write(put_twice).ok());
    EXPECT_EQ(Get("c"), "2");
}

TEST_F(ReferenceKVTest, InvalidBatchChangesNothing)
{
    const std::string long_key(ReferenceKV::kMaxKeySize + 1, 'k');
    const std::string long_value(ReferenceKV::kMaxValueSize + 1, 'v');
    const std::pair<std::string, std::string> bad_puts[] = {{"", "x"}, {long_key, "x"}, {"m", long_value}};

    for (const auto& [bad_key, bad_value] : bad_puts) {
        WriteBatch batch;
        batch.Put("a", "1");
        batch.Put(bad_key, bad_value);
        batch.Put("b", "2");
        const SeqNum before = CurrentSeq();

        EXPECT_EQ(kv_.Write(batch).code, Status::Code::kInvalidArgument);
        EXPECT_FALSE(Get("a").has_value());
        EXPECT_FALSE(Get("b").has_value());
        EXPECT_EQ(CurrentSeq(), before);
    }
}

TEST_F(ReferenceKVTest, SizeLimitsAreInclusive)
{
    const std::string max_key(ReferenceKV::kMaxKeySize, 'k');
    const std::string max_value(ReferenceKV::kMaxValueSize, 'v');
    ASSERT_TRUE(kv_.Put(max_key, max_value).ok());
    EXPECT_EQ(Get(max_key), max_value);
}

TEST_F(ReferenceKVTest, EmptyBatch)
{
    const SeqNum before = CurrentSeq();
    EXPECT_TRUE(kv_.Write(WriteBatch{}).ok());
    EXPECT_EQ(CurrentSeq(), before);
}

TEST_F(ReferenceKVTest, BatchAdvancesSeqByOpCount)
{
    const SeqNum before = CurrentSeq();
    WriteBatch batch;
    batch.Put("a", "1");
    batch.Delete("b");
    batch.Put("a", "2");
    ASSERT_TRUE(kv_.Write(batch).ok());
    EXPECT_EQ(CurrentSeq(), before + 3);
}

TEST_F(ReferenceKVTest, SnapshotReads)
{
    kv_.Put("a", "1");
    const Snapshot* s = kv_.GetSnapshot();
    EXPECT_EQ(s->seq(), 1u);

    kv_.Put("a", "2");
    kv_.Delete("a");
    kv_.Put("b", "9");

    EXPECT_FALSE(Get("a").has_value());
    EXPECT_EQ(Get("a", s), "1");
    EXPECT_FALSE(Get("b", s).has_value());
    kv_.ReleaseSnapshot(s);
}

TEST_F(ReferenceKVTest, SnapshotSeesWholeBatchOrNone)
{
    const Snapshot* before = kv_.GetSnapshot();
    WriteBatch batch;
    batch.Put("a", "1");
    batch.Put("b", "2");
    batch.Put("c", "3");
    ASSERT_TRUE(kv_.Write(batch).ok());
    const Snapshot* after = kv_.GetSnapshot();

    for (const char* key : {"a", "b", "c"}) {
        EXPECT_FALSE(Get(key, before).has_value()) << key;
        EXPECT_TRUE(Get(key, after).has_value()) << key;
    }
    kv_.ReleaseSnapshot(before);
    kv_.ReleaseSnapshot(after);
}

TEST_F(ReferenceKVTest, MultipleSnapshotsSeeTheirOwnVersion)
{
    kv_.Put("a", "1");
    const Snapshot* s1 = kv_.GetSnapshot();
    kv_.Put("a", "2");
    const Snapshot* s2 = kv_.GetSnapshot();
    kv_.Delete("a");
    const Snapshot* s3 = kv_.GetSnapshot();
    kv_.Put("a", "4");

    EXPECT_EQ(Get("a", s1), "1");
    EXPECT_EQ(Get("a", s2), "2");
    EXPECT_FALSE(Get("a", s3).has_value());
    EXPECT_EQ(Get("a"), "4");
    for (const Snapshot* s : {s1, s2, s3})
        kv_.ReleaseSnapshot(s);
}

TEST_F(ReferenceKVTest, IteratorBasics)
{
    auto empty = kv_.NewIterator();
    EXPECT_FALSE(empty->Valid());
    empty->SeekToFirst();
    EXPECT_FALSE(empty->Valid());

    kv_.Put("c", "3");
    kv_.Put("a", "1");
    kv_.Put("d", "4");
    kv_.Put("b", "2");
    kv_.Delete("c");

    auto it = kv_.NewIterator();
    EXPECT_FALSE(it->Valid());  // not positioned until a seek
    it->SeekToFirst();
    EXPECT_EQ(Drain(*it), (Entries{{"a", "1"}, {"b", "2"}, {"d", "4"}}));
}

TEST_F(ReferenceKVTest, IteratorSeek)
{
    kv_.Put("b", "2");
    kv_.Put("d", "4");
    kv_.Put("f", "6");
    auto it = kv_.NewIterator();

    it->Seek("d");  // existing key
    ASSERT_TRUE(it->Valid());
    EXPECT_EQ(it->key(), "d");

    it->Seek("c");  // between two keys
    ASSERT_TRUE(it->Valid());
    EXPECT_EQ(it->key(), "d");

    it->Seek("a");  // before the first key
    ASSERT_TRUE(it->Valid());
    EXPECT_EQ(it->key(), "b");

    it->Seek("g");  // past the last key
    EXPECT_FALSE(it->Valid());
}

TEST_F(ReferenceKVTest, IteratorIsIsolatedFromLaterWrites)
{
    kv_.Put("a", "1");
    kv_.Put("b", "2");
    const Entries original{{"a", "1"}, {"b", "2"}};

    auto latest = kv_.NewIterator();
    const Snapshot* s = kv_.GetSnapshot();
    kv_.Put("a", "changed");
    kv_.Delete("b");
    kv_.Put("c", "3");
    auto from_snapshot = kv_.NewIterator(s);  // created after the writes, reads at s
    kv_.Put("d", "4");

    latest->SeekToFirst();
    EXPECT_EQ(Drain(*latest), original);
    from_snapshot->SeekToFirst();
    EXPECT_EQ(Drain(*from_snapshot), original);
    kv_.ReleaseSnapshot(s);
}

TEST_F(ReferenceKVTest, KeysAreArbitraryBytesInByteOrder)
{
    using namespace std::string_literals;
    const std::string high = "\x80"s;
    kv_.Put("b", "4");
    kv_.Put(high, "5");
    kv_.Put("a\x01"s, "3");
    kv_.Put("a\0"s, "2");
    kv_.Put("a", "1");

    EXPECT_EQ(Get("a\0"s), "2");
    EXPECT_EQ(Get(high), "5");
    EXPECT_EQ(Scan(), (Entries{{"a", "1"}, {"a\0"s, "2"}, {"a\x01"s, "3"}, {"b", "4"}, {high, "5"}}));
}

TEST_F(ReferenceKVTest, ConcurrentWritersAndReaders)
{
    constexpr int kWriters = 8;
    constexpr int kKeysPerWriter = 10'000;
    constexpr int kReaders = 4;
    auto key_of = [](int writer, int i) { return "w" + std::to_string(writer) + "-" + std::to_string(i); };

    std::atomic<bool> writers_done{false};
    std::atomic<bool> all_ok{true};
    std::vector<std::thread> writers;
    std::vector<std::thread> readers;

    for (int w = 0; w < kWriters; ++w) {
        writers.emplace_back([&, w] {
            std::mt19937 rng(static_cast<unsigned>(w));
            std::uniform_int_distribution<int> batch_size(1, 100);
            for (int i = 0; i < kKeysPerWriter;) {
                WriteBatch batch;
                for (int n = batch_size(rng); n > 0 && i < kKeysPerWriter; --n, ++i)
                    batch.Put(key_of(w, i), std::to_string(i));
                if (!kv_.Write(batch).ok())
                    all_ok = false;
            }
        });
    }
    // Each scan copies the whole store under the lock, so back-to-back scans
    // starve the writers. Readers take a bounded number of spaced-out scans.
    constexpr int kMaxScansPerReader = 20;
    for (int r = 0; r < kReaders; ++r) {
        readers.emplace_back([&] {
            for (int scan = 0; scan < kMaxScansPerReader && !writers_done; ++scan) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                const Snapshot* s = kv_.GetSnapshot();
                auto it = kv_.NewIterator(s);
                std::string prev;
                bool first = true;
                for (it->SeekToFirst(); it->Valid(); it->Next()) {
                    if (!first && !(prev < it->key()))  // sorted and duplicate-free
                        all_ok = false;
                    prev = it->key();
                    first = false;
                }
                kv_.ReleaseSnapshot(s);
            }
        });
    }

    for (auto& t : writers)
        t.join();
    writers_done = true;
    for (auto& t : readers)
        t.join();

    EXPECT_TRUE(all_ok);
    for (int w = 0; w < kWriters; ++w)
        for (int i = 0; i < kKeysPerWriter; ++i)
            ASSERT_EQ(Get(key_of(w, i)), std::to_string(i)) << key_of(w, i);
    EXPECT_EQ(Scan().size(), static_cast<size_t>(kWriters * kKeysPerWriter));
}

}
}
