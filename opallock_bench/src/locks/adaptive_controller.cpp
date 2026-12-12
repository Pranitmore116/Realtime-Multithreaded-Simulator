#include "locks/adaptive_controller.hpp"

#include <algorithm>
#include <utility>

namespace opallock {

std::string_view to_string(AdaptiveContentionState state) noexcept {
    switch (state) {
        case AdaptiveContentionState::LowContention:
            return "LOW_CONTENTION";
        case AdaptiveContentionState::ModerateContention:
            return "MODERATE_CONTENTION";
        case AdaptiveContentionState::HighContention:
            return "HIGH_CONTENTION";
    }
    return "UNKNOWN_STATE";
}

AdaptivePhaseController::AdaptivePhaseController(
    AdaptiveControllerConfig config,
    std::chrono::steady_clock::time_point initial_time
)
    : config_(config),
      start_time_(initial_time),
      last_eval_time_(initial_time),
      last_transition_time_(initial_time) {
    const AdaptivePolicy initial = policy_for_state(AdaptiveContentionState::LowContention);
    cached_state_.store(static_cast<std::uint8_t>(initial.state), std::memory_order_relaxed);
    cached_batch_size_.store(initial.target_batch_size, std::memory_order_relaxed);
    cached_max_retries_.store(initial.optimistic_max_retries, std::memory_order_relaxed);
    cached_backpressure_.store(initial.backpressure_spins, std::memory_order_relaxed);
}

AdaptivePolicy AdaptivePhaseController::current_policy_fast() const noexcept {
    return AdaptivePolicy{
        .state = static_cast<AdaptiveContentionState>(cached_state_.load(std::memory_order_relaxed)),
        .target_batch_size = cached_batch_size_.load(std::memory_order_relaxed),
        .optimistic_max_retries = cached_max_retries_.load(std::memory_order_relaxed),
        .backpressure_spins = cached_backpressure_.load(std::memory_order_relaxed),
    };
}

AdaptivePolicy AdaptivePhaseController::policy_for_state(AdaptiveContentionState state) const noexcept {
    switch (state) {
        case AdaptiveContentionState::LowContention:
            return AdaptivePolicy{
                .state = AdaptiveContentionState::LowContention,
                .target_batch_size = std::max<std::size_t>(1, config_.low_batch_size),
                .optimistic_max_retries = config_.low_optimistic_max_retries,
                .backpressure_spins = 0,
            };
        case AdaptiveContentionState::ModerateContention:
            return AdaptivePolicy{
                .state = AdaptiveContentionState::ModerateContention,
                .target_batch_size = std::max<std::size_t>(1, config_.moderate_batch_size),
                .optimistic_max_retries = config_.moderate_optimistic_max_retries,
                .backpressure_spins = 0,
            };
        case AdaptiveContentionState::HighContention:
            return AdaptivePolicy{
                .state = AdaptiveContentionState::HighContention,
                .target_batch_size = std::max<std::size_t>(1, config_.high_batch_size),
                .optimistic_max_retries = config_.high_optimistic_max_retries,
                .backpressure_spins = config_.high_backpressure_spins,
            };
    }
    return AdaptivePolicy{};
}

std::pair<AdaptiveContentionState, std::string_view>
AdaptivePhaseController::compute_next_state_with_hysteresis(
    AdaptiveContentionState current,
    const AdaptiveObservation& obs
) const noexcept {
    auto high_trigger_reason = [&]() -> std::string_view {
        if (obs.optimistic_abort_rate >= config_.high_enter_abort_rate) return "high_abort_rate";
        if (obs.write_ratio >= config_.high_enter_write_ratio) return "high_write_ratio";
        if (obs.queue_utilization >= config_.high_enter_queue_util) return "high_queue_utilization";
        if (obs.smo_frequency >= config_.high_enter_smo_rate) return "high_smo_frequency";
        if (obs.avg_lock_wait_ns >= config_.high_enter_wait_ns) return "high_lock_wait_ns";
        return "";
    };

    const std::string_view high_reason = high_trigger_reason();
    const bool high_trigger = !high_reason.empty();

    const bool high_hold =
        obs.optimistic_abort_rate >= config_.high_exit_abort_rate ||
        obs.write_ratio >= config_.high_exit_write_ratio ||
        obs.queue_utilization >= config_.moderate_enter_queue_util ||
        obs.smo_frequency >= (config_.high_enter_smo_rate * 0.6);

    auto moderate_trigger_reason = [&]() -> std::string_view {
        if (obs.optimistic_abort_rate >= config_.moderate_enter_abort_rate) return "moderate_abort_rate";
        if (obs.write_ratio >= config_.moderate_enter_write_ratio) return "moderate_write_ratio";
        if (obs.queue_utilization >= config_.moderate_enter_queue_util) return "moderate_queue_utilization";
        return "";
    };

    const std::string_view moderate_reason = moderate_trigger_reason();
    const bool moderate_trigger = !moderate_reason.empty();

    const bool moderate_hold =
        obs.optimistic_abort_rate >= config_.moderate_exit_abort_rate ||
        obs.write_ratio >= config_.moderate_exit_write_ratio ||
        obs.queue_utilization >= (config_.moderate_enter_queue_util * 0.5);

    switch (current) {
        case AdaptiveContentionState::LowContention:
            if (high_trigger) {
                return {AdaptiveContentionState::HighContention, high_reason};
            }
            if (moderate_trigger) {
                return {AdaptiveContentionState::ModerateContention, moderate_reason};
            }
            return {AdaptiveContentionState::LowContention, ""};

        case AdaptiveContentionState::ModerateContention:
            if (high_trigger) {
                return {AdaptiveContentionState::HighContention, high_reason};
            }
            if (!moderate_hold) {
                return {AdaptiveContentionState::LowContention, "contention_dropped_below_moderate_exit"};
            }
            return {AdaptiveContentionState::ModerateContention, ""};

        case AdaptiveContentionState::HighContention:
            if (high_hold) {
                return {AdaptiveContentionState::HighContention, ""};
            }
            if (moderate_hold) {
                return {AdaptiveContentionState::ModerateContention, "contention_eased_below_high_exit"};
            }
            return {AdaptiveContentionState::LowContention, "contention_dropped_below_moderate_exit"};
    }
    return {current, ""};
}

void AdaptivePhaseController::accumulate_elapsed_locked(std::chrono::steady_clock::time_point now) noexcept {
    if (now <= last_eval_time_) {
        return;
    }
    const auto delta = std::chrono::duration_cast<std::chrono::nanoseconds>(now - last_eval_time_).count();
    const std::uint64_t delta_ns = delta > 0 ? static_cast<std::uint64_t>(delta) : 0ULL;
    switch (state_) {
        case AdaptiveContentionState::LowContention:
            time_in_low_ns_ += delta_ns;
            break;
        case AdaptiveContentionState::ModerateContention:
            time_in_moderate_ns_ += delta_ns;
            break;
        case AdaptiveContentionState::HighContention:
            time_in_high_ns_ += delta_ns;
            break;
    }
    last_eval_time_ = now;
}

AdaptivePolicy AdaptivePhaseController::evaluate(
    const AdaptiveObservation& obs,
    std::chrono::steady_clock::time_point now
) {
    std::lock_guard<std::mutex> guard(eval_mutex_);
    accumulate_elapsed_locked(now);

    if (!config_.enabled) {
        return policy_for_state(state_);
    }

    constexpr double kEmaAlpha = 0.35;
    if (!ema_initialized_) {
        ema_abort_rate_ = obs.optimistic_abort_rate;
        ema_write_ratio_ = obs.write_ratio;
        ema_initialized_ = true;
    } else {
        ema_abort_rate_ = kEmaAlpha * obs.optimistic_abort_rate + (1.0 - kEmaAlpha) * ema_abort_rate_;
        ema_write_ratio_ = kEmaAlpha * obs.write_ratio + (1.0 - kEmaAlpha) * ema_write_ratio_;
    }

    AdaptiveObservation smoothed_obs = obs;
    smoothed_obs.optimistic_abort_rate = ema_abort_rate_;
    smoothed_obs.write_ratio = ema_write_ratio_;

    const auto [desired, reason] = compute_next_state_with_hysteresis(state_, smoothed_obs);
    if (desired != state_) {
        const auto since_last =
            std::chrono::duration_cast<std::chrono::milliseconds>(now - last_transition_time_).count();
        const bool cooldown_expired =
            !has_transitioned_ || (since_last >= 0 && static_cast<std::uint64_t>(since_last) >= config_.cooldown_ms);

        if (cooldown_expired) {
            const AdaptiveContentionState prev = state_;
            state_ = desired;
            has_transitioned_ = true;
            last_transition_time_ = now;
            ++state_transitions_;
            const auto since_start =
                std::chrono::duration_cast<std::chrono::nanoseconds>(now - start_time_).count();
            last_transition_epoch_ns_ = since_start > 0 ? static_cast<std::uint64_t>(since_start) : 0ULL;

            transition_history_.push_back(AdaptiveTransitionEvent{
                .from_state = prev,
                .to_state = state_,
                .timestamp_ns = last_transition_epoch_ns_,
                .trigger_reason = std::string(reason),
            });

            const AdaptivePolicy updated = policy_for_state(state_);
            cached_state_.store(static_cast<std::uint8_t>(updated.state), std::memory_order_relaxed);
            cached_batch_size_.store(updated.target_batch_size, std::memory_order_relaxed);
            cached_max_retries_.store(updated.optimistic_max_retries, std::memory_order_relaxed);
            cached_backpressure_.store(updated.backpressure_spins, std::memory_order_relaxed);
        } else {
            ++cooldown_activations_;
        }
    }

    return policy_for_state(state_);
}

AdaptiveObservation AdaptivePhaseController::compute_observation(
    const IndexMetricsSnapshot& prev,
    const IndexMetricsSnapshot& curr,
    std::size_t queue_depth,
    std::size_t queue_capacity
) noexcept {
    AdaptiveObservation obs{};

    const std::uint64_t d_reads =
        curr.read_operations >= prev.read_operations ? curr.read_operations - prev.read_operations : 0;
    const std::uint64_t d_writes =
        curr.write_operations >= prev.write_operations ? curr.write_operations - prev.write_operations : 0;
    const std::uint64_t total_ops = d_reads + d_writes;
    if (total_ops > 0) {
        obs.write_ratio = static_cast<double>(d_writes) / static_cast<double>(total_ops);
    }

    const std::uint64_t d_att =
        curr.optimistic_attempts >= prev.optimistic_attempts ? curr.optimistic_attempts - prev.optimistic_attempts : 0;
    const std::uint64_t d_fail =
        curr.optimistic_validations_failed >= prev.optimistic_validations_failed
            ? curr.optimistic_validations_failed - prev.optimistic_validations_failed
            : 0;
    if (d_att >= 128) {
        obs.optimistic_abort_rate = static_cast<double>(d_fail) / static_cast<double>(d_att);
    }

    if (queue_capacity > 0) {
        obs.queue_utilization = std::min(1.0, static_cast<double>(queue_depth) / static_cast<double>(queue_capacity));
    }

    const std::uint64_t d_proc =
        curr.updates_processed >= prev.updates_processed ? curr.updates_processed - prev.updates_processed : 0;
    const std::uint64_t d_batches =
        curr.batches_formed >= prev.batches_formed ? curr.batches_formed - prev.batches_formed : 0;
    if (d_batches > 0) {
        obs.avg_batch_size = static_cast<double>(d_proc) / static_cast<double>(d_batches);
    }

    const std::uint64_t d_smos =
        (curr.leaf_splits + curr.internal_splits + curr.root_splits) >=
                (prev.leaf_splits + prev.internal_splits + prev.root_splits)
            ? (curr.leaf_splits + curr.internal_splits + curr.root_splits) -
                  (prev.leaf_splits + prev.internal_splits + prev.root_splits)
            : 0;
    if (d_writes >= 64) {
        obs.smo_frequency = static_cast<double>(d_smos) / static_cast<double>(d_writes);
    }

    const std::uint64_t d_wait =
        curr.lock_wait_ns >= prev.lock_wait_ns ? curr.lock_wait_ns - prev.lock_wait_ns : 0;
    const std::uint64_t d_wait_samples =
        curr.lock_wait_samples >= prev.lock_wait_samples ? curr.lock_wait_samples - prev.lock_wait_samples : 0;
    if (d_wait_samples >= 32) {
        obs.avg_lock_wait_ns = d_wait / d_wait_samples;
    }

    return obs;
}

AdaptiveControllerMetrics AdaptivePhaseController::metrics_snapshot(
    std::chrono::steady_clock::time_point now
) const {
    std::lock_guard<std::mutex> guard(eval_mutex_);
    std::uint64_t low = time_in_low_ns_;
    std::uint64_t mod = time_in_moderate_ns_;
    std::uint64_t high = time_in_high_ns_;
    if (now > last_eval_time_) {
        const auto delta = std::chrono::duration_cast<std::chrono::nanoseconds>(now - last_eval_time_).count();
        const std::uint64_t delta_ns = delta > 0 ? static_cast<std::uint64_t>(delta) : 0ULL;
        switch (state_) {
            case AdaptiveContentionState::LowContention:
                low += delta_ns;
                break;
            case AdaptiveContentionState::ModerateContention:
                mod += delta_ns;
                break;
            case AdaptiveContentionState::HighContention:
                high += delta_ns;
                break;
        }
    }
    return AdaptiveControllerMetrics{
        .current_state = static_cast<std::uint8_t>(state_),
        .state_transitions = state_transitions_,
        .last_transition_epoch_ns = last_transition_epoch_ns_,
        .time_in_low_ns = low,
        .time_in_moderate_ns = mod,
        .time_in_high_ns = high,
        .cooldown_activations = cooldown_activations_,
    };
}

std::vector<AdaptiveTransitionEvent> AdaptivePhaseController::transition_history() const {
    std::lock_guard<std::mutex> guard(eval_mutex_);
    return transition_history_;
}

void AdaptivePhaseController::reset(std::chrono::steady_clock::time_point now) {
    std::lock_guard<std::mutex> guard(eval_mutex_);
    state_ = AdaptiveContentionState::LowContention;
    start_time_ = now;
    last_eval_time_ = now;
    last_transition_time_ = now;
    has_transitioned_ = false;
    ema_initialized_ = false;
    ema_abort_rate_ = 0.0;
    ema_write_ratio_ = 0.0;
    state_transitions_ = 0;
    last_transition_epoch_ns_ = 0;
    time_in_low_ns_ = 0;
    time_in_moderate_ns_ = 0;
    time_in_high_ns_ = 0;
    cooldown_activations_ = 0;
    transition_history_.clear();
    const AdaptivePolicy initial = policy_for_state(state_);
    cached_state_.store(static_cast<std::uint8_t>(initial.state), std::memory_order_relaxed);
    cached_batch_size_.store(initial.target_batch_size, std::memory_order_relaxed);
    cached_max_retries_.store(initial.optimistic_max_retries, std::memory_order_relaxed);
    cached_backpressure_.store(initial.backpressure_spins, std::memory_order_relaxed);
}

}  // namespace opallock
