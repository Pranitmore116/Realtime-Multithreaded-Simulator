#include "common/types.hpp"
#include "index/bplus_tree.hpp"
#include "index/concurrent_index.hpp"
#include "locks/index_lock.hpp"
#include "locks/mcs_lock.hpp"
#include "locks/opal_hybrid_lock.hpp"
#include "locks/rw_lock.hpp"
#include "locks/versioned_lock.hpp"
#include "metrics/benchmark_metrics.hpp"
#include "workload/workload_config.hpp"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {

int g_failures = 0;

void check_impl(bool condition, std::string_view expr, int line) {
    if (!condition) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << '\n';
    }
}

#define OPALLOCK_CHECK(cond) check_impl(static_cast<bool>(cond), #cond, __LINE__)

void test_cpp20_compiler_configuration() {
#if defined(_MSVC_LANG)
    OPALLOCK_CHECK(_MSVC_LANG >= 202002L);
#endif
    OPALLOCK_CHECK(__cplusplus >= 202002L);

    const int raw_values[] = {1, 2, 4, 8, 16};
    const std::span<const int> view(raw_values);
    OPALLOCK_CHECK(view.size() == 5);
    OPALLOCK_CHECK(view.back() == 16);
}

void test_common_type_definitions() {
    using namespace opallock;

    static_assert(sizeof(Key) == 8);
    static_assert(sizeof(Value) == 8);
    static_assert(std::is_unsigned_v<Key>);
    static_assert(std::is_unsigned_v<Value>);

    OPALLOCK_CHECK(to_string(OpType::Get) == "GET");
    OPALLOCK_CHECK(to_string(OpType::Update) == "UPDATE");
    OPALLOCK_CHECK(to_string(OpType::Insert) == "INSERT");
    OPALLOCK_CHECK(to_string(OpType::RangeScan) == "RANGE_SCAN");

    OPALLOCK_CHECK(classify_operation(OpType::Get, false) == SyncOpClass::OptimisticRead);
    OPALLOCK_CHECK(classify_operation(OpType::RangeScan, false) == SyncOpClass::OptimisticRead);
    OPALLOCK_CHECK(classify_operation(OpType::Update, false) == SyncOpClass::BatchedUpdate);
    OPALLOCK_CHECK(classify_operation(OpType::Insert, false) == SyncOpClass::BatchedUpdate);
    OPALLOCK_CHECK(classify_operation(OpType::Insert, true) == SyncOpClass::StructuralModification);

    OPALLOCK_CHECK(provenance_of(LockMode::PessimisticRW) == LockProvenance::ConventionalBaseline);
    OPALLOCK_CHECK(provenance_of(LockMode::OptimisticVersion) == LockProvenance::ConventionalBaseline);
    OPALLOCK_CHECK(provenance_of(LockMode::McsExclusive) == LockProvenance::ConventionalBaseline);
    OPALLOCK_CHECK(provenance_of(LockMode::OpalHybrid) == LockProvenance::OpalInspiredMechanism);
    OPALLOCK_CHECK(provenance_of(LockMode::AdaptiveExtension) == LockProvenance::OriginalProjectExtension);

    OPALLOCK_CHECK(parse_lock_mode("opal_hybrid") == LockMode::OpalHybrid);
    OPALLOCK_CHECK(parse_distribution("zipfian") == DistributionType::Zipfian);
    OPALLOCK_CHECK(!parse_lock_mode("nonexistent_lock").has_value());
}

void test_workload_configuration_validity() {
    using namespace opallock;

    const auto ycsb_a = make_ycsb_a_workload();
    const auto ycsb_b = make_ycsb_b_workload();
    const auto ycsb_e = make_ycsb_e_workload();
    const auto dyn = make_dynamic_phase_shift_workload();

    std::string err;
    OPALLOCK_CHECK(ycsb_a.is_valid(&err));
    OPALLOCK_CHECK(ycsb_b.is_valid(&err));
    OPALLOCK_CHECK(ycsb_e.is_valid(&err));
    OPALLOCK_CHECK(dyn.is_valid(&err));
    OPALLOCK_CHECK(ycsb_a.mix.get_pct == 50 && ycsb_a.mix.update_pct == 50);
    OPALLOCK_CHECK(ycsb_b.mix.get_pct == 95 && ycsb_b.mix.update_pct == 5);
    OPALLOCK_CHECK(ycsb_e.mix.range_scan_pct == 95 && ycsb_e.mix.insert_pct == 5);
    OPALLOCK_CHECK(dyn.phases.size() == 3);

    // Reject invalid operation mix (does not sum to 100%).
    WorkloadConfig bad_mix = ycsb_a;
    bad_mix.mix.update_pct = 40;
    OPALLOCK_CHECK(!bad_mix.is_valid(&err));

    // Reject invalid scan bounds.
    WorkloadConfig bad_scan = ycsb_e;
    bad_scan.range_scan_min = 60;
    bad_scan.range_scan_max = 50;
    OPALLOCK_CHECK(!bad_scan.is_valid(&err));

    // Validate distribution boundaries.
    OPALLOCK_CHECK((DistributionConfig{DistributionType::Uniform, 0.0}.is_valid()));
    OPALLOCK_CHECK((DistributionConfig{DistributionType::Zipfian, 0.99}.is_valid()));
    OPALLOCK_CHECK(!(DistributionConfig{DistributionType::Zipfian, 0.0}.is_valid()));
    OPALLOCK_CHECK(!(DistributionConfig{DistributionType::Zipfian, 1.0}.is_valid()));

    // Reject invalid ExperimentConfig.
    ExperimentConfig bad_exp;
    bad_exp.distributions.push_back(DistributionConfig{DistributionType::Uniform, 0.0});
    bad_exp.workloads.push_back(ycsb_a);
    OPALLOCK_CHECK(bad_exp.is_valid(&err));

    bad_exp.thread_counts.clear();
    OPALLOCK_CHECK(!bad_exp.is_valid(&err));
}

void test_index_interface_compilation() {
    using namespace opallock;

    std::unique_ptr<IConcurrentIndex> index = std::make_unique<PartitionedBPlusTree>(
        PartitionedBPlusTreeConfig{
            .partition_count = 16,
            .leaf_capacity = 64,
            .internal_capacity = 64,
            .expected_initial_keys = 1'000'000,
            .lock_mode = LockMode::OpalHybrid,
        }
    );

    OPALLOCK_CHECK(index->lock_mode() == LockMode::OpalHybrid);
    OPALLOCK_CHECK(index->implementation_status() == ImplementationStatus::StubOnly);
    OPALLOCK_CHECK(index->stats().partition_count == 16);

    Value val = 42;
    std::vector<KeyValue> scan_out;
    const KeyValue sample_entries[] = {{1, 10}, {2, 20}};
    OPALLOCK_CHECK(index->get(1, val) == IndexStatus::NotImplemented);
    OPALLOCK_CHECK(index->update(1, 99) == IndexStatus::NotImplemented);
    OPALLOCK_CHECK(index->insert(3, 30) == IndexStatus::NotImplemented);
    OPALLOCK_CHECK(index->range_scan(1, 10, scan_out) == IndexStatus::NotImplemented);
    OPALLOCK_CHECK(index->bulk_load(sample_entries) == IndexStatus::NotImplemented);

    bool threw_invalid = false;
    try {
        (void)PartitionedBPlusTree(PartitionedBPlusTreeConfig{.partition_count = 0});
    } catch (const std::invalid_argument&) {
        threw_invalid = true;
    }
    OPALLOCK_CHECK(threw_invalid);
}

void test_lock_interface_compilation_and_stub_safety() {
    using namespace opallock;

    static_assert(SharedExclusiveLockable<RwLock>);
    static_assert(OptimisticVersionLockable<VersionedLock>);
    static_assert(McsQueueLockable<McsLock>);
    static_assert(OperationAwareBatchLockable<OpalHybridLock>);

    OPALLOCK_CHECK(RwLock::capabilities().provenance == LockProvenance::ConventionalBaseline);
    OPALLOCK_CHECK(VersionedLock::capabilities().supports_optimistic_reads);
    OPALLOCK_CHECK(OpalHybridLock::capabilities().provenance == LockProvenance::OpalInspiredMechanism);
    OPALLOCK_CHECK(OpalHybridLock::capabilities().supports_optimistic_reads);
    OPALLOCK_CHECK(OpalHybridLock::capabilities().supports_batched_updates);
    OPALLOCK_CHECK(OpalHybridLock::capabilities().uses_mcs_smo_queue);

    RwLock rw;
    VersionedLock ver;
    McsLock mcs;
    OpalHybridLock opal;
    McsQNode qnode;

    OPALLOCK_CHECK(!rw.is_implemented());
    OPALLOCK_CHECK(!ver.is_implemented());
    OPALLOCK_CHECK(!mcs.is_implemented());
    OPALLOCK_CHECK(!opal.is_implemented());

    OPALLOCK_CHECK(!ver.try_begin_read().has_value());
    OPALLOCK_CHECK(!ver.validate_read(VersionToken{0}));
    OPALLOCK_CHECK(!opal.try_begin_read().has_value());
    OPALLOCK_CHECK(!opal.validate_read(VersionToken{0}));
    OPALLOCK_CHECK(opal.flush_pending_updates() == 0);

    auto dummy_apply = [](void*, void*) noexcept {};
    const UpdateBatchTask task{
        .apply_fn = dummy_apply,
        .context = nullptr,
        .target_key = 10,
        .new_value = 20,
    };
    OPALLOCK_CHECK(task.is_well_formed());
    OPALLOCK_CHECK(!opal.try_submit_update(task));

    auto expect_logic_error = [](auto fn) {
        try {
            fn();
            return false;
        } catch (const std::logic_error&) {
            return true;
        }
    };

    OPALLOCK_CHECK(expect_logic_error([&] { RwLock::SharedGuard g(rw); (void)g; }));
    OPALLOCK_CHECK(expect_logic_error([&] { RwLock::ExclusiveGuard g(rw); (void)g; }));
    OPALLOCK_CHECK(expect_logic_error([&] { VersionedLock::WriteGuard g(ver); (void)g; }));
    OPALLOCK_CHECK(expect_logic_error([&] { McsLock::McsGuard g(mcs, qnode); (void)g; }));
    OPALLOCK_CHECK(expect_logic_error([&] { OpalHybridLock::SmoGuard g(opal, qnode); (void)g; }));

    // Ensure CSV formatter refuses to emit unmeasured records.
    OPALLOCK_CHECK(!benchmark_csv_header().empty());
    const BenchmarkResult unmeasured{};
    OPALLOCK_CHECK(expect_logic_error([&] { (void)format_benchmark_csv_row(unmeasured); }));
}

void test_config_loading(const std::filesystem::path& config_path) {
    using namespace opallock;

    const auto loaded = load_experiment_config_yaml(config_path);
    if (!loaded.ok) {
        std::cerr << "Config load error: " << loaded.error_message << '\n';
    }
    OPALLOCK_CHECK(loaded.ok);
    if (!loaded.ok) {
        return;
    }

    const auto& cfg = loaded.config;
    OPALLOCK_CHECK(cfg.initial_index_keys == 1'000'000);
    OPALLOCK_CHECK(cfg.range_scan_min == 10);
    OPALLOCK_CHECK(cfg.range_scan_max == 50);
    OPALLOCK_CHECK(cfg.warmup_seconds > 0);
    OPALLOCK_CHECK(cfg.measurement_seconds > 0);
    OPALLOCK_CHECK(cfg.repetitions >= 1);

    const std::vector<std::uint32_t> expected_threads{1, 2, 4, 8, 16};
    OPALLOCK_CHECK(cfg.thread_counts == expected_threads);
    OPALLOCK_CHECK(cfg.lock_modes.size() == 4);
    OPALLOCK_CHECK(cfg.distributions.size() == 2);
    OPALLOCK_CHECK(cfg.distributions[0].type == DistributionType::Uniform);
    OPALLOCK_CHECK(cfg.distributions[1].type == DistributionType::Zipfian);
    OPALLOCK_CHECK(cfg.distributions[1].zipf_theta > 0.98 && cfg.distributions[1].zipf_theta < 1.0);
    OPALLOCK_CHECK(cfg.workloads.size() == 4);
    OPALLOCK_CHECK(cfg.workloads[0].preset == WorkloadPreset::YcsbA);
    OPALLOCK_CHECK(cfg.workloads[1].preset == WorkloadPreset::YcsbB);
    OPALLOCK_CHECK(cfg.workloads[2].preset == WorkloadPreset::YcsbE);
    OPALLOCK_CHECK(cfg.workloads[3].preset == WorkloadPreset::DynamicPhaseShift);
    OPALLOCK_CHECK(cfg.workloads[3].phases.size() == 3);

    // Verify clean failure on missing file.
    const auto missing = load_experiment_config_yaml(config_path.parent_path() / "does_not_exist.yaml");
    OPALLOCK_CHECK(!missing.ok);

    // Verify clean failure on malformed mix file.
    const auto tmp_bad = std::filesystem::temp_directory_path() / "opallock_invalid_test.yaml";
    {
        std::ofstream out(tmp_bad);
        out << "experiment_name: bad\n"
            << "initial_index_keys: 100\n"
            << "key_space_size: 200\n"
            << "warmup_seconds: 1\n"
            << "measurement_seconds: 1\n"
            << "repetitions: 1\n"
            << "range_scan_min: 10\n"
            << "range_scan_max: 50\n"
            << "thread_counts: [1]\n"
            << "lock_modes:\n  - pessimistic_rw\n"
            << "distributions:\n  - type: uniform\n"
            << "workloads:\n  - name: broken\n    preset: ycsb_a\n    get_pct: 10\n    update_pct: 10\n";
    }
    const auto bad_loaded = load_experiment_config_yaml(tmp_bad);
    std::error_code ec;
    std::filesystem::remove(tmp_bad, ec);
    OPALLOCK_CHECK(!bad_loaded.ok);
}

}  // namespace

int main(int argc, char* argv[]) {
    std::filesystem::path config_path =
#ifdef OPALLOCK_DEFAULT_CONFIG_PATH
        OPALLOCK_DEFAULT_CONFIG_PATH;
#else
        "config/experiments.yaml";
#endif

    const std::span<char*> args(argv, argc > 0 ? static_cast<std::size_t>(argc) : 0U);
    for (std::size_t i = 1; i + 1 < args.size(); ++i) {
        if (std::string_view(args[i]) == "--config") {
            config_path = args[i + 1];
        }
    }

    test_cpp20_compiler_configuration();
    test_common_type_definitions();
    test_workload_configuration_validity();
    test_index_interface_compilation();
    test_lock_interface_compilation_and_stub_safety();
    test_config_loading(config_path);

    if (g_failures == 0) {
        std::cout << "[PASS] All OpalLock-Bench Phase 1 foundation tests passed.\n";
        return 0;
    }

    std::cerr << "[FAIL] " << g_failures << " foundation test assertion(s) failed.\n";
    return 1;
}
