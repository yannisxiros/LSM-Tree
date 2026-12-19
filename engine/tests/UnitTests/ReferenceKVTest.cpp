#include <gtest/gtest.h>

#include <Engine/ReferenceKV.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace lsm {
namespace {

bool Ok(const Status& s)
{
    return s.code == Status::Code::OK;
}

class ReferenceKVTest : public ::testing::Test {
 protected:
    std::optional<std::string> Get(std::string_view key, const Snapshot* snapshot = nullptr)
    {
        std::optional<std::string> value = "stale";  // Get must reset it on a miss
        EXPECT_TRUE(Ok(kv_.Get(key, &value, snapshot)));
        return value;
    }

    SeqNum CurrentSeq() { return kv_.GetSnapshot()->seq(); }

    refLSM kv_;
};

// ---- Basic operations -------------------------------------------------------

TEST_F(ReferenceKVTest, PutThenGet)
{
    ASSERT_TRUE(Ok(kv_.Put("a", "1")));
    EXPECT_EQ(Get("a"), "1");
}

TEST_F(ReferenceKVTest, GetOfAbsentKeyIsNotFound)
{
    EXPECT_FALSE(Get("absent").has_value());
    kv_.Put("a", "1");
    EXPECT_FALSE(Get("b").has_value());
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
    ASSERT_TRUE(Ok(kv_.Delete("a")));
    EXPECT_FALSE(Get("a").has_value());
}

TEST_F(ReferenceKVTest, DeleteOfNeverInsertedKey)
{
    EXPECT_TRUE(Ok(kv_.Delete("never-inserted")));
    EXPECT_FALSE(Get("never-inserted").has_value());
}

TEST_F(ReferenceKVTest, ReinsertAfterDelete)
{
    kv_.Put("a", "1");
    kv_.Delete("a");
    kv_.Put("a", "3");
    EXPECT_EQ(Get("a"), "3");
}

TEST_F(ReferenceKVTest, EmptyValueIsNotADelete)
{
    kv_.Put("a", "");
    EXPECT_EQ(Get("a"), "");
}

TEST_F(ReferenceKVTest, LargeValue)
{
    const std::string big(1 << 20, 'v');
    kv_.Put("a", big);
    EXPECT_EQ(Get("a"), big);
}

TEST_F(ReferenceKVTest, KeysAreArbitraryBytes)
{
    using namespace std::string_literals;
    kv_.Put("a", "1");
    kv_.Put("a\0"s, "2");  // a distinct key from "a"
    kv_.Put("\x80\xff"s, "3");

    EXPECT_EQ(Get("a"), "1");
    EXPECT_EQ(Get("a\0"s), "2");
    EXPECT_EQ(Get("\x80\xff"s), "3");
    EXPECT_FALSE(Get("a\0\0"s).has_value());
}

// ---- Batches ----------------------------------------------------------------

TEST_F(ReferenceKVTest, BatchAppliesOpsInOrder)
{
    OpBatch put_then_delete;
    put_then_delete.Put("a", "1");
    put_then_delete.Delete("a");
    ASSERT_TRUE(Ok(kv_.Write(put_then_delete)));
    EXPECT_FALSE(Get("a").has_value());

    OpBatch delete_then_put;
    delete_then_put.Delete("b");
    delete_then_put.Put("b", "2");
    ASSERT_TRUE(Ok(kv_.Write(delete_then_put)));
    EXPECT_EQ(Get("b"), "2");

    OpBatch put_twice;
    put_twice.Put("c", "1");
    put_twice.Put("c", "2");
    ASSERT_TRUE(Ok(kv_.Write(put_twice)));
    EXPECT_EQ(Get("c"), "2");
}

TEST_F(ReferenceKVTest, EmptyBatchChangesNothing)
{
    kv_.Put("a", "1");
    const SeqNum before = CurrentSeq();
    EXPECT_TRUE(Ok(kv_.Write(OpBatch{})));
    EXPECT_EQ(CurrentSeq(), before);
    EXPECT_EQ(Get("a"), "1");
}

// ---- Sequence numbers -------------------------------------------------------

TEST_F(ReferenceKVTest, EmptyStoreIsAtSeqZero)
{
    EXPECT_EQ(CurrentSeq(), 0u);
}

TEST_F(ReferenceKVTest, EachOpAdvancesSeqByOne)
{
    kv_.Put("a", "1");
    EXPECT_EQ(CurrentSeq(), 1u);
    kv_.Delete("a");
    EXPECT_EQ(CurrentSeq(), 2u);
    kv_.Delete("never-inserted");  // still a write: it adds a tombstone
    EXPECT_EQ(CurrentSeq(), 3u);
}

TEST_F(ReferenceKVTest, BatchAdvancesSeqByOpCount)
{
    const SeqNum before = CurrentSeq();
    OpBatch batch;
    batch.Put("a", "1");
    batch.Delete("b");
    batch.Put("a", "2");
    ASSERT_TRUE(Ok(kv_.Write(batch)));
    EXPECT_EQ(CurrentSeq(), before + 3);
}

TEST_F(ReferenceKVTest, TakingSnapshotsDoesNotAdvanceSeq)
{
    kv_.Put("a", "1");
    auto s1 = kv_.GetSnapshot();
    auto s2 = kv_.GetSnapshot();
    EXPECT_EQ(s1->seq(), 1u);
    EXPECT_EQ(s2->seq(), 1u);
    kv_.Put("b", "2");
    EXPECT_EQ(CurrentSeq(), 2u);
}

// ---- Snapshots --------------------------------------------------------------

TEST_F(ReferenceKVTest, SnapshotReads)
{
    kv_.Put("a", "1");  // seq 1
    auto s = kv_.GetSnapshot();
    ASSERT_EQ(s->seq(), 1u);

    kv_.Put("a", "2");
    kv_.Delete("a");
    kv_.Put("b", "9");

    EXPECT_FALSE(Get("a").has_value());
    EXPECT_EQ(Get("b"), "9");
    EXPECT_EQ(Get("a", s.get()), "1");
    EXPECT_FALSE(Get("b", s.get()).has_value());
}

TEST_F(ReferenceKVTest, SnapshotOfEmptyStoreSeesNothing)
{
    auto s = kv_.GetSnapshot();
    kv_.Put("a", "1");
    EXPECT_FALSE(Get("a", s.get()).has_value());
}

TEST_F(ReferenceKVTest, SnapshotRightAfterFirstWriteSeesIt)
{
    kv_.Put("a", "1");
    auto s = kv_.GetSnapshot();
    kv_.Put("a", "2");
    EXPECT_EQ(Get("a", s.get()), "1");
}

TEST_F(ReferenceKVTest, SnapshotBeforeKeyExistedSeesNothing)
{
    kv_.Put("other", "x");
    auto s = kv_.GetSnapshot();
    kv_.Put("a", "1");
    EXPECT_FALSE(Get("a", s.get()).has_value());
}

TEST_F(ReferenceKVTest, SnapshotSeesTombstone)
{
    kv_.Put("a", "1");
    kv_.Delete("a");
    auto s = kv_.GetSnapshot();
    kv_.Put("a", "2");
    EXPECT_FALSE(Get("a", s.get()).has_value());
    EXPECT_EQ(Get("a"), "2");
}

TEST_F(ReferenceKVTest, SnapshotSeesWholeBatchOrNone)
{
    auto before = kv_.GetSnapshot();
    OpBatch batch;
    batch.Put("a", "1");
    batch.Put("b", "2");
    batch.Put("c", "3");
    ASSERT_TRUE(Ok(kv_.Write(batch)));
    auto after = kv_.GetSnapshot();

    for (const char* key : {"a", "b", "c"}) {
        EXPECT_FALSE(Get(key, before.get()).has_value()) << key;
        EXPECT_TRUE(Get(key, after.get()).has_value()) << key;
    }
}

TEST_F(ReferenceKVTest, MultipleSnapshotsSeeTheirOwnVersion)
{
    kv_.Put("a", "1");
    auto s1 = kv_.GetSnapshot();
    kv_.Put("a", "2");
    auto s2 = kv_.GetSnapshot();
    kv_.Delete("a");
    auto s3 = kv_.GetSnapshot();
    kv_.Put("a", "4");
    auto s4 = kv_.GetSnapshot();

    EXPECT_EQ(Get("a", s1.get()), "1");
    EXPECT_EQ(Get("a", s2.get()), "2");
    EXPECT_FALSE(Get("a", s3.get()).has_value());
    EXPECT_EQ(Get("a", s4.get()), "4");
    EXPECT_EQ(Get("a"), "4");
}

TEST_F(ReferenceKVTest, SnapshotBetweenManyVersions)
{
    // Versions of "a" at seqs 1..10 with values "1".."10"; a snapshot at each seq
    // must see exactly the value written at that seq.
    std::vector<std::unique_ptr<const Snapshot>> snaps;
    for (int i = 1; i <= 10; ++i) {
        kv_.Put("a", std::to_string(i));
        snaps.push_back(kv_.GetSnapshot());
    }
    for (int i = 1; i <= 10; ++i)
        EXPECT_EQ(Get("a", snaps[static_cast<size_t>(i - 1)].get()), std::to_string(i)) << "seq " << i;
}

TEST_F(ReferenceKVTest, ReleasingOneSnapshotDoesNotAffectOthers)
{
    kv_.Put("a", "1");
    auto s1 = kv_.GetSnapshot();
    kv_.Put("a", "2");
    auto s2 = kv_.GetSnapshot();
    s1.reset();  // releases s1
    EXPECT_EQ(Get("a", s2.get()), "2");
}

// ---- Concurrency ------------------------------------------------------------

// 8 writers each write 10,000 keys of their own, in order, through batches of
// random size, while 4 readers take snapshots. At every snapshot, each writer's
// visible keys must be exactly a prefix 0..k-1 that ends on a batch boundary:
// no gaps (later writes never visible without earlier ones) and no partial batch.
TEST_F(ReferenceKVTest, ConcurrentWritersAndSnapshotReaders)
{
    constexpr int kWriters = 8;
    constexpr int kKeysPerWriter = 10'000;
    constexpr int kReaders = 4;
    constexpr int kScansPerReader = 20;
    auto key_of = [](int writer, int i) { return "w" + std::to_string(writer) + "-" + std::to_string(i); };

    // Batch sizes are fixed up front so readers know where the boundaries are.
    // batch_ends[w] holds, after each of writer w's batches, how many keys are written.
    std::vector<std::vector<int>> batch_ends(kWriters);
    for (int w = 0; w < kWriters; ++w) {
        std::mt19937 rng(static_cast<unsigned>(w));
        std::uniform_int_distribution<int> batch_size(1, 100);
        for (int end = 0; end < kKeysPerWriter;) {
            end = std::min(end + batch_size(rng), kKeysPerWriter);
            batch_ends[static_cast<size_t>(w)].push_back(end);
        }
    }

    std::atomic<bool> writers_done{false};
    std::atomic<bool> all_ok{true};
    std::vector<std::thread> writers;
    std::vector<std::thread> readers;

    for (int w = 0; w < kWriters; ++w) {
        writers.emplace_back([&, w] {
            int begin = 0;
            for (int end : batch_ends[static_cast<size_t>(w)]) {
                OpBatch batch;
                for (int i = begin; i < end; ++i)
                    batch.Put(key_of(w, i), std::to_string(i));
                if (!Ok(kv_.Write(batch)))
                    all_ok = false;
                begin = end;
            }
        });
    }

    // Each check reads a whole writer's key range under one snapshot; spacing the
    // checks out keeps readers from hogging the store's lock.
    for (int r = 0; r < kReaders; ++r) {
        readers.emplace_back([&, r] {
            for (int scan = 0; scan < kScansPerReader && !writers_done; ++scan) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                const int w = (r + scan) % kWriters;
                auto snap = kv_.GetSnapshot();
                auto visible = [&](int i) {
                    std::optional<std::string> v;
                    kv_.Get(key_of(w, i), &v, snap.get());
                    return v;
                };

                int k = 0;
                while (k < kKeysPerWriter && visible(k) == std::to_string(k))
                    ++k;
                for (int i = k; i < kKeysPerWriter; ++i)
                    if (visible(i).has_value())  // a gap: key i visible without key k
                        all_ok = false;
                const auto& ends = batch_ends[static_cast<size_t>(w)];
                if (k != 0 && !std::binary_search(ends.begin(), ends.end(), k))  // partial batch
                    all_ok = false;
            }
        });
    }

    for (auto& t : writers)
        t.join();
    writers_done = true;
    for (auto& t : readers)
        t.join();

    EXPECT_TRUE(all_ok);
    EXPECT_EQ(CurrentSeq(), static_cast<SeqNum>(kWriters) * kKeysPerWriter);
    for (int w = 0; w < kWriters; ++w)
        for (int i = 0; i < kKeysPerWriter; ++i)
            ASSERT_EQ(Get(key_of(w, i)), std::to_string(i)) << key_of(w, i);
}

}
}
