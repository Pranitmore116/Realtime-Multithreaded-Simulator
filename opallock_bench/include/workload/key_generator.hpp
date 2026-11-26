#pragma once

#include "common/types.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <random>
#include <string>

namespace opallock::benchmarks {

/// Deterministic key mapping layout reserving interleaved slots for collision-free inserts.
/// Initial key `i` in `[0, dataset_size)` maps to `i * key_stride`.
/// Partitioned space covers `[0, dataset_size * key_stride)`.
struct KeyDomainLayout {
    std::size_t dataset_size{1'000'000};
    std::uint64_t key_stride{16};

    [[nodiscard]] constexpr std::size_t key_space_size() const noexcept {
        return dataset_size * static_cast<std::size_t>(key_stride);
    }

    [[nodiscard]] Key key_for_index(std::uint64_t index) const noexcept {
        return (index % static_cast<std::uint64_t>(dataset_size)) * key_stride;
    }

    /// Generates a unique key outside initial `0 mod key_stride` slots,
    /// distributed uniformly across partitions before extending past key_space_size.
    [[nodiscard]] Key insert_key_for_seq(std::uint64_t global_unique_seq) const noexcept;
};

/// Hot-key concentration window used in Phase 2 of the Phase-Shift workload.
struct HotRegionConfig {
    std::size_t hot_region_start{0};
    std::size_t hot_region_size{1'000};
    double hot_access_probability{0.90};

    [[nodiscard]] bool validate(std::size_t dataset_size, std::string* error_out = nullptr) const;
};

/// Precomputed immutable Zipfian constants (Gray et al. inversion + optional
/// exact Feistel cycle-walking permutation so hot ranks spread across partitions).
///
/// Assumptions & Limitations:
///   - Valid for `0.0 < theta < 1.0` (default `0.99`).
///   - Precomputing `zetan` takes O(N) once at setup time before timed execution.
///   - Scrambled mode applies a bijective 4-round Feistel permutation over `[0, N)`,
///     preserving exact Zipfian rank frequencies without clustering rank-0..k in Partition 0.
class ZipfianTable {
public:
    ZipfianTable(std::size_t item_count, double theta, bool scramble = true);

    [[nodiscard]] std::uint64_t sample(std::mt19937_64& rng) const noexcept;
    [[nodiscard]] std::size_t item_count() const noexcept { return n_; }
    [[nodiscard]] double theta() const noexcept { return theta_; }
    [[nodiscard]] bool is_scrambled() const noexcept { return scramble_; }

    /// Exposed for testing the bijection property of the scrambling permutation.
    [[nodiscard]] std::uint64_t scramble_rank(std::uint64_t rank) const noexcept;

private:
    std::size_t n_{1};
    double theta_{0.99};
    bool scramble_{true};
    double alpha_{0.0};
    double zetan_{1.0};
    double eta_{0.0};
    double pow_half_theta_{0.5};
    unsigned half_bits_{1};
    std::uint64_t half_mask_{1};
};

/// Per-thread deterministic sampler for key indices and operation rolls.
class ThreadKeySampler {
public:
    ThreadKeySampler(
        std::uint64_t seed,
        std::size_t thread_id,
        KeyDistribution distribution,
        const ZipfianTable* zipf_table,
        KeyDomainLayout domain,
        HotRegionConfig hot_region = {}
    );

    /// Sample an index in `[0, domain.dataset_size)`. When `use_hot_region` is true,
    /// accesses concentrate in `[hot_region_start, hot_region_start + hot_region_size)`
    /// with probability `hot_access_probability`.
    [[nodiscard]] std::uint64_t next_index(bool use_hot_region);

    /// Uniform random roll in `[0, 99]` for selecting workload operation types.
    [[nodiscard]] std::uint32_t next_op_roll();

private:
    std::mt19937_64 rng_;
    KeyDistribution distribution_;
    const ZipfianTable* zipf_table_{nullptr};
    KeyDomainLayout domain_;
    HotRegionConfig hot_region_;
    std::uniform_int_distribution<std::uint64_t> uniform_dist_;
    std::uniform_int_distribution<std::uint64_t> hot_dist_;
    std::uniform_int_distribution<std::uint32_t> op_roll_dist_{0, 99};
    std::uniform_real_distribution<double> unit_dist_{0.0, 1.0};
};

}  // namespace opallock::benchmarks
