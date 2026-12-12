#pragma once

#include "locks/index_lock.hpp"
#include "metrics/benchmark_metrics.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace opallock {

/// Contention regimes tracked by the original AdaptivePhaseController extension.
enum class AdaptiveContentionState : std::uint8_t {
    LowContention = 0,
    ModerateContention = 1,
    HighContention = 2,
};

[[nodiscard]] std::string_view to_string(AdaptiveContentionState state) noexcept;

/// Recorded transition event for post-run analysis and logging.
struct AdaptiveTransitionEvent {
    AdaptiveContentionState from_state{AdaptiveContentionState::LowContention};
    AdaptiveContentionState to_state{AdaptiveContentionState::LowContention};
    std::uint64_t timestamp_ns{0};
    std::string trigger_reason;
};

/// Configurable thresholds, hysteresis bands, and cooldown policy.
struct AdaptiveControllerConfig {
    bool enabled{false};
    std::uint64_t cooldown_ms{250};
    std::uint64_t evaluation_interval_ops{16384};

    // Enter / exit hysteresis thresholds for optimistic validation failure rate.
    double moderate_enter_abort_rate{0.15};
    double moderate_exit_abort_rate{0.08};
    double high_enter_abort_rate{0.40};
    double high_exit_abort_rate{0.25};

    // Enter / exit hysteresis thresholds for write ratio.
    double moderate_enter_write_ratio{0.35};
    double moderate_exit_write_ratio{0.20};
    double high_enter_write_ratio{0.70};
    double high_exit_write_ratio{0.50};

    // Queue utilization, SMO frequency, and wait-time triggers.
    double moderate_enter_queue_util{0.35};
    double high_enter_queue_util{0.75};
    double high_enter_smo_rate{0.15};
    std::uint64_t high_enter_wait_ns{20'000};

    // Tuned policy outputs per regime (never compromises correctness or mutual exclusion).
    std::size_t low_batch_size{4};
    std::size_t moderate_batch_size{16};
    std::size_t high_batch_size{32};
    std::uint32_t low_optimistic_max_retries{16};
    std::uint32_t moderate_optimistic_max_retries{8};
    std::uint32_t high_optimistic_max_retries{2};
    std::uint32_t high_backpressure_spins{8};
};

/// Observed workload and contention signals fed into AdaptivePhaseController.
struct AdaptiveObservation {
    double optimistic_abort_rate{0.0};
    double write_ratio{0.0};
    double queue_utilization{0.0};
    double avg_batch_size{0.0};
    double smo_frequency{0.0};
    std::uint64_t avg_lock_wait_ns{0};
};

/// Active tuning parameters produced by AdaptivePhaseController.
struct AdaptivePolicy {
    AdaptiveContentionState state{AdaptiveContentionState::LowContention};
    std::size_t target_batch_size{4};
    std::uint32_t optimistic_max_retries{16};
    std::uint32_t backpressure_spins{0};
};

/// Original Project Extension (distinct from the VLDB 2026 OPAL paper):
/// Periodically adapts batch size, optimistic retry budget, and bounded
/// backpressure across workload phase shifts using hysteresis and cooldown,
/// without ever altering correctness invariants or synchronization safety.
class AdaptivePhaseController {
public:
    explicit AdaptivePhaseController(
        AdaptiveControllerConfig config = {},
        std::chrono::steady_clock::time_point initial_time = std::chrono::steady_clock::now()
    );

    AdaptivePhaseController(const AdaptivePhaseController&) = delete;
    AdaptivePhaseController& operator=(const AdaptivePhaseController&) = delete;

    [[nodiscard]] bool is_enabled() const noexcept { return config_.enabled; }
    [[nodiscard]] const AdaptiveControllerConfig& config() const noexcept { return config_; }

    /// Fast lock-free snapshot of the current tuning policy for worker hot paths.
    [[nodiscard]] AdaptivePolicy current_policy_fast() const noexcept;

    /// Evaluate observed signals and possibly transition state (respecting hysteresis & cooldown).
    [[nodiscard]] AdaptivePolicy evaluate(
        const AdaptiveObservation& obs,
        std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now()
    );

    /// Compute an observation from a delta between two IndexMetricsSnapshot readings.
    [[nodiscard]] static AdaptiveObservation compute_observation(
        const IndexMetricsSnapshot& prev,
        const IndexMetricsSnapshot& curr,
        std::size_t queue_depth,
        std::size_t queue_capacity
    ) noexcept;

    [[nodiscard]] AdaptiveControllerMetrics metrics_snapshot(
        std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now()
    ) const;

    [[nodiscard]] std::vector<AdaptiveTransitionEvent> transition_history() const;

    void reset(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());

private:
    [[nodiscard]] AdaptivePolicy policy_for_state(AdaptiveContentionState state) const noexcept;
    [[nodiscard]] std::pair<AdaptiveContentionState, std::string_view> compute_next_state_with_hysteresis(
        AdaptiveContentionState current,
        const AdaptiveObservation& obs
    ) const noexcept;
    void accumulate_elapsed_locked(std::chrono::steady_clock::time_point now) noexcept;

    AdaptiveControllerConfig config_{};
    mutable std::mutex eval_mutex_{};

    AdaptiveContentionState state_{AdaptiveContentionState::LowContention};
    std::chrono::steady_clock::time_point start_time_;
    std::chrono::steady_clock::time_point last_eval_time_;
    std::chrono::steady_clock::time_point last_transition_time_;
    bool has_transitioned_{false};
    bool ema_initialized_{false};
    double ema_abort_rate_{0.0};
    double ema_write_ratio_{0.0};

    std::uint64_t state_transitions_{0};
    std::uint64_t last_transition_epoch_ns_{0};
    std::uint64_t time_in_low_ns_{0};
    std::uint64_t time_in_moderate_ns_{0};
    std::uint64_t time_in_high_ns_{0};
    std::uint64_t cooldown_activations_{0};
    std::vector<AdaptiveTransitionEvent> transition_history_;

    // Lock-free cached fields for zero-mutex worker policy reads.
    alignas(kCacheLineBytes) std::atomic<std::uint8_t> cached_state_{0};
    std::atomic<std::size_t> cached_batch_size_{4};
    std::atomic<std::uint32_t> cached_max_retries_{16};
    std::atomic<std::uint32_t> cached_backpressure_{0};
};

}  // namespace opallock
