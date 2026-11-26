#include "workload/key_generator.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace opallock::benchmarks {
namespace {

[[nodiscard]] std::uint64_t splitmix32_round(std::uint64_t x, std::uint64_t round_key) noexcept {
    std::uint64_t z = x + 0x9e3779b97f4a7c15ULL + round_key * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27U)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31U);
}

}  // namespace

Key KeyDomainLayout::insert_key_for_seq(std::uint64_t global_unique_seq) const noexcept {
    const std::uint64_t n = static_cast<std::uint64_t>(std::max<std::size_t>(1, dataset_size));
    const std::uint64_t sub_slots = key_stride > 1 ? (key_stride - 1ULL) : 1ULL;
    const std::uint64_t layer = global_unique_seq / n;
    if (layer < sub_slots && key_stride > 1) {
        const std::uint64_t bucket = global_unique_seq % n;
        return bucket * key_stride + 1ULL + layer;
    }
    return n * key_stride + (global_unique_seq - sub_slots * n);
}

bool HotRegionConfig::validate(std::size_t dataset_size, std::string* error_out) const {
    if (dataset_size == 0) {
        if (error_out != nullptr) *error_out = "dataset_size must be > 0";
        return false;
    }
    if (hot_region_size == 0) {
        if (error_out != nullptr) *error_out = "hot_region_size must be > 0";
        return false;
    }
    if (hot_region_start >= dataset_size) {
        if (error_out != nullptr) *error_out = "hot_region_start must be < dataset_size";
        return false;
    }
    if (!std::isfinite(hot_access_probability) || hot_access_probability < 0.0 || hot_access_probability > 1.0) {
        if (error_out != nullptr) *error_out = "hot_access_probability must be in [0.0, 1.0]";
        return false;
    }
    return true;
}

ZipfianTable::ZipfianTable(std::size_t item_count, double theta, bool scramble)
    : n_(item_count), theta_(theta), scramble_(scramble) {
    if (n_ == 0) {
        throw std::invalid_argument("ZipfianTable item_count must be > 0");
    }
    if (!std::isfinite(theta_) || theta_ <= 0.0 || theta_ >= 1.0) {
        throw std::invalid_argument("ZipfianTable theta must be in (0.0, 1.0)");
    }

    // Compute exact zeta(n_, theta_) once at setup time.
    double sum = 0.0;
    for (std::size_t i = 1; i <= n_; ++i) {
        sum += 1.0 / std::pow(static_cast<double>(i), theta_);
    }
    zetan_ = sum;
    pow_half_theta_ = std::pow(0.5, theta_);
    const double zeta2 = 1.0 + pow_half_theta_;
    alpha_ = 1.0 / (1.0 - theta_);
    if (n_ > 2) {
        const double denom = 1.0 - (zeta2 / zetan_);
        const double num = 1.0 - std::pow(2.0 / static_cast<double>(n_), 1.0 - theta_);
        eta_ = denom > 0.0 ? (num / denom) : 0.0;
    }

    // Determine even bit width 2*half_bits_ >= ceil(log2(n_)) for exact Feistel bijection.
    unsigned bits = 2;
    while ((1ULL << bits) < n_ && bits < 62U) {
        bits += 2U;
    }
    half_bits_ = bits / 2U;
    half_mask_ = (1ULL << half_bits_) - 1ULL;
}

std::uint64_t ZipfianTable::scramble_rank(std::uint64_t rank) const noexcept {
    if (!scramble_ || n_ <= 1) {
        return rank % n_;
    }
    std::uint64_t x = rank;
    do {
        std::uint64_t left = (x >> half_bits_) & half_mask_;
        std::uint64_t right = x & half_mask_;
        for (std::uint64_t round = 0; round < 4ULL; ++round) {
            const std::uint64_t next_left = right;
            const std::uint64_t f = splitmix32_round(right, round) & half_mask_;
            right = left ^ f;
            left = next_left;
        }
        x = (left << half_bits_) | right;
    } while (x >= n_);
    return x;
}

std::uint64_t ZipfianTable::sample(std::mt19937_64& rng) const noexcept {
    if (n_ <= 1) {
        return 0;
    }
    std::uniform_real_distribution<double> dist(0.0, 1.0);
    const double u = dist(rng);
    const double uz = u * zetan_;

    std::uint64_t rank = 0;
    if (uz < 1.0) {
        rank = 0;
    } else if (uz < 1.0 + pow_half_theta_) {
        rank = 1;
    } else {
        const double raw = static_cast<double>(n_) * std::pow(eta_ * u - eta_ + 1.0, alpha_);
        rank = raw >= 0.0 ? static_cast<std::uint64_t>(raw) : 0ULL;
        if (rank >= n_) {
            rank = static_cast<std::uint64_t>(n_ - 1);
        }
    }

    return scramble_ ? scramble_rank(rank) : rank;
}

ThreadKeySampler::ThreadKeySampler(
    std::uint64_t seed,
    std::size_t thread_id,
    KeyDistribution distribution,
    const ZipfianTable* zipf_table,
    KeyDomainLayout domain,
    HotRegionConfig hot_region
)
    : rng_(seed ^ (static_cast<std::uint64_t>(thread_id + 1) * 0x9e3779b97f4a7c15ULL)),
      distribution_(distribution),
      zipf_table_(zipf_table),
      domain_(domain),
      hot_region_(hot_region),
      uniform_dist_(0, domain.dataset_size > 0 ? static_cast<std::uint64_t>(domain.dataset_size - 1) : 0ULL),
      hot_dist_(
          static_cast<std::uint64_t>(domain.dataset_size > 0
              ? std::min(hot_region.hot_region_start, domain.dataset_size - 1)
              : 0ULL),
          static_cast<std::uint64_t>(domain.dataset_size > 0
              ? std::min(
                    domain.dataset_size - 1,
                    hot_region.hot_region_start + std::max<std::size_t>(1, hot_region.hot_region_size) - 1
                )
              : 0ULL)
      ) {}

std::uint64_t ThreadKeySampler::next_index(bool use_hot_region) {
    if (use_hot_region && unit_dist_(rng_) < hot_region_.hot_access_probability) {
        return hot_dist_(rng_);
    }
    if (distribution_ == KeyDistribution::Zipfian && zipf_table_ != nullptr) {
        return zipf_table_->sample(rng_);
    }
    return uniform_dist_(rng_);
}

std::uint32_t ThreadKeySampler::next_op_roll() {
    return op_roll_dist_(rng_);
}

}  // namespace opallock::benchmarks
