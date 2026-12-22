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
#include <utility>
#include <vector>

namespace lsm {
namespace {

using Entries = std::vector<std::pair<std::string, std::string>>;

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

    // Copies out everything from the iterator's current position to the end.
    static Entries Drain(Iterator& it)
    {
        Entries out;
        for (; it.Valid(); it.Next())
            out.emplace_back(it.key(), it.value());
        EXPECT_TRUE(Ok(it.status()));
        return out;
    }

    Entries Scan(const Snapshot* snapshot = nullptr)
    {
        auto it = kv_.NewIterator(snapshot);
        it->SeekToFirst();
        return Drain(*it);
    }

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

// ---- Iterators --------------------------------------------------------------

TEST_F(ReferenceKVTest, IteratorOnEmptyStore)
{
    auto it = kv_.NewIterator();
    EXPECT_FALSE(it->Valid());
    it->SeekToFirst();
    EXPECT_FALSE(it->Valid());
    it->Seek("a");
    EXPECT_FALSE(it->Valid());
    EXPECT_TRUE(Ok(it->status()));
}

TEST_F(ReferenceKVTest, IteratorStartsUnpositioned)
{
    kv_.Put("a", "1");
    auto it = kv_.NewIterator();
    EXPECT_FALSE(it->Valid());  // not positioned until a seek
    it->SeekToFirst();
    EXPECT_TRUE(it->Valid());
}

TEST_F(ReferenceKVTest, IteratorYieldsLiveKeysInOrder)
{
    kv_.Put("c", "3");
    kv_.Put("a", "1");
    kv_.Put("d", "old");
    kv_.Put("b", "2");
    kv_.Delete("c");
    kv_.Put("d", "4");
    kv_.Delete("never-inserted");

    EXPECT_EQ(Scan(), (Entries{{"a", "1"}, {"b", "2"}, {"d", "4"}}));
}

TEST_F(ReferenceKVTest, IteratorShowsReinsertedKey)
{
    kv_.Put("a", "1");
    kv_.Delete("a");
    kv_.Put("a", "2");
    EXPECT_EQ(Scan(), (Entries{{"a", "2"}}));
}

TEST_F(ReferenceKVTest, IteratorShowsEmptyValues)
{
    kv_.Put("a", "");
    EXPECT_EQ(Scan(), (Entries{{"a", ""}}));
}

TEST_F(ReferenceKVTest, IteratorSeek)
{
    kv_.Put("b", "2");
    kv_.Put("d", "4");
    kv_.Put("f", "6");
    kv_.Put("e", "5");
    kv_.Delete("e");
    auto it = kv_.NewIterator();

    it->Seek("d");  // existing key
    ASSERT_TRUE(it->Valid());
    EXPECT_EQ(it->key(), "d");
    EXPECT_EQ(it->value(), "4");

    it->Seek("c");  // between two keys
    ASSERT_TRUE(it->Valid());
    EXPECT_EQ(it->key(), "d");

    it->Seek("e");  // a deleted key: lands on the next live one
    ASSERT_TRUE(it->Valid());
    EXPECT_EQ(it->key(), "f");

    it->Seek("a");  // before the first key
    ASSERT_TRUE(it->Valid());
    EXPECT_EQ(it->key(), "b");

    it->Seek("g");  // past the last key
    EXPECT_FALSE(it->Valid());

    it->Seek("");  // the empty string sorts before every key
    ASSERT_TRUE(it->Valid());
    EXPECT_EQ(it->key(), "b");
}

TEST_F(ReferenceKVTest, IteratorSeekThenNextWalksTheRest)
{
    for (const char* k : {"a", "b", "c", "d"})
        kv_.Put(k, k);
    auto it = kv_.NewIterator();
    it->Seek("b");
    EXPECT_EQ(Drain(*it), (Entries{{"b", "b"}, {"c", "c"}, {"d", "d"}}));

    it->SeekToFirst();  // seeking again after reaching the end restarts
    EXPECT_EQ(Drain(*it).size(), 4u);
}

TEST_F(ReferenceKVTest, IteratorKeysInByteOrder)
{
    using namespace std::string_literals;
    const std::string high = "\x80"s;
    kv_.Put("b", "4");
    kv_.Put(high, "5");
    kv_.Put("a\x01"s, "3");
    kv_.Put("a\0"s, "2");
    kv_.Put("a", "1");

    // Bytes compare as unsigned: 0x80 sorts after 'b'.
    EXPECT_EQ(Scan(), (Entries{{"a", "1"}, {"a\0"s, "2"}, {"a\x01"s, "3"}, {"b", "4"}, {high, "5"}}));
}

TEST_F(ReferenceKVTest, IteratorIgnoresLaterWrites)
{
    kv_.Put("a", "1");
    kv_.Put("b", "2");
    auto it = kv_.NewIterator();  // reads at the latest seq at creation

    kv_.Put("a", "changed");
    kv_.Delete("b");
    kv_.Put("c", "3");

    it->SeekToFirst();
    EXPECT_EQ(Drain(*it), (Entries{{"a", "1"}, {"b", "2"}}));
    EXPECT_EQ(Scan(), (Entries{{"a", "changed"}, {"c", "3"}}));
}

TEST_F(ReferenceKVTest, IteratorAtSnapshot)
{
    kv_.Put("a", "1");
    kv_.Put("b", "2");
    kv_.Delete("gone");
    auto s = kv_.GetSnapshot();

    kv_.Put("a", "changed");
    kv_.Delete("b");
    kv_.Put("c", "3");

    // Created after the writes, but reads at s.
    EXPECT_EQ(Scan(s.get()), (Entries{{"a", "1"}, {"b", "2"}}));
}

TEST_F(ReferenceKVTest, IteratorAtSnapshotOfEmptyStore)
{
    auto s = kv_.GetSnapshot();
    kv_.Put("a", "1");
    EXPECT_TRUE(Scan(s.get()).empty());
}

TEST_F(ReferenceKVTest, IteratorOutlivesItsSnapshot)
{
    kv_.Put("a", "1");
    auto s = kv_.GetSnapshot();
    auto it = kv_.NewIterator(s.get());
    kv_.Put("a", "2");
    s.reset();  // releasing the snapshot must not change what the iterator sees

    it->SeekToFirst();
    EXPECT_EQ(Drain(*it), (Entries{{"a", "1"}}));
}

TEST_F(ReferenceKVTest, IteratorAgreesWithGet)
{
    // Random puts and deletes over a small key space; at several snapshots, the
    // iterator must list exactly the keys Get finds, with the same values.
    std::mt19937 rng(7);
    std::uniform_int_distribution<int> key_dist(0, 30);
    std::uniform_int_distribution<int> op_dist(0, 2);  // 2 in 3 puts
    std::vector<std::unique_ptr<const Snapshot>> snaps;
    for (int i = 0; i < 500; ++i) {
        const std::string key = "k" + std::to_string(key_dist(rng));
        if (op_dist(rng) == 0)
            kv_.Delete(key);
        else
            kv_.Put(key, std::to_string(i));
        if (i % 50 == 0)
            snaps.push_back(kv_.GetSnapshot());
    }
    snaps.push_back(nullptr);  // and the latest state

    for (const auto& s : snaps) {
        Entries expected;
        for (int k = 0; k <= 30; ++k) {  // "k0", "k1", "k10", ... : sort to match byte order
            const std::string key = "k" + std::to_string(k);
            if (auto v = Get(key, s.get()))
                expected.emplace_back(key, *v);
        }
        std::sort(expected.begin(), expected.end());
        EXPECT_EQ(Scan(s.get()), expected) << "at seq " << (s ? s->seq() : CurrentSeq());
    }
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

// Iterators step through the live store one move at a time, so a writer can change
// the map between steps: overwriting and deleting keys the iterator hasn't reached,
// and inserting new keys right next to them. Each iterator must still see exactly
// the state at its creation.
TEST_F(ReferenceKVTest, IteratorsWalkWhileWritersWrite)
{
    constexpr int kKeys = 2'000;
    constexpr int kReaders = 4;
    auto key_of = [](int i) {
        std::string digits = std::to_string(i);
        return "k" + std::string(5 - digits.size(), '0') + digits;  // fixed width: byte order = numeric order
    };

    Entries original;
    for (int i = 0; i < kKeys; ++i) {
        kv_.Put(key_of(i), std::to_string(i));
        original.emplace_back(key_of(i), std::to_string(i));
    }

    std::vector<std::unique_ptr<Iterator>> iters;
    for (int r = 0; r < kReaders; ++r)
        iters.push_back(kv_.NewIterator());

    std::atomic<bool> all_ok{true};
    std::thread writer([&] {
        for (int round = 0; round < 3; ++round) {
            for (int i = 0; i < kKeys; ++i) {
                kv_.Put(key_of(i), "changed");
                kv_.Put(key_of(i) + "+", "new");  // a new key sorting right after key i
                if (i % 3 == 0)
                    kv_.Delete(key_of(i));
            }
        }
    });

    std::vector<std::thread> readers;
    for (int r = 0; r < kReaders; ++r) {
        readers.emplace_back([&, r] {
            Iterator& it = *iters[static_cast<size_t>(r)];
            Entries seen;
            for (it.SeekToFirst(); it.Valid(); it.Next())
                seen.emplace_back(it.key(), it.value());
            if (seen != original)
                all_ok = false;
        });
    }

    writer.join();
    for (auto& t : readers)
        t.join();
    EXPECT_TRUE(all_ok);
}

}
}
