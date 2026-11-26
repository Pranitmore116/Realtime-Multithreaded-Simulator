#pragma once

#include "common/types.hpp"

#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <thread>
#include <type_traits>

#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#include <intrin.h>
#endif

namespace opallock {

inline constexpr std::size_t kCacheLineBytes = 64;

/// Architecture-friendly spin-wait backoff hint for spinlocks and retry loops.
inline void cpu_relax() noexcept {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    _mm_pause();
#elif defined(__x86_64__) || defined(__i386__)
    __builtin_ia32_pause();
#elif defined(__aarch64__) || defined(__arm__)
    __asm__ volatile("yield" ::: "memory");
#else
    std::this_thread::yield();
#endif
}

/// Capability metadata exposing the synchronization semantics and Phase status
/// of a lock implementation without forcing incompatible lock protocols behind
/// a single blocking virtual interface.
struct LockCapabilities {
    LockMode mode{LockMode::PessimisticRW};
    LockProvenance provenance{LockProvenance::ConventionalBaseline};
    bool supports_shared_reads{false};
    bool supports_optimistic_reads{false};
    bool supports_batched_updates{false};
    bool uses_mcs_smo_queue{false};
    ImplementationStatus status{ImplementationStatus::StubOnly};
};

/// Optimistic validation token observed before reading an index node.
/// Even versions indicate a quiescent state; odd versions indicate an active writer/SMO.
struct VersionToken {
    std::uint64_t version{0};

    [[nodiscard]] constexpr bool is_quiescent() const noexcept {
        return (version & 1ULL) == 0ULL;
    }

    friend constexpr bool operator==(VersionToken, VersionToken) noexcept = default;
};

/// Caller-owned queue node used by MCS queue locks and OPAL SMO exclusive paths.
/// Must remain pinned at a stable address for the full lifetime of the lock guard.
struct alignas(kCacheLineBytes) McsQNode {
    std::atomic<McsQNode*> next{nullptr};
    std::atomic<bool> locked{false};

    McsQNode() noexcept = default;
    McsQNode(const McsQNode&) = delete;
    McsQNode& operator=(const McsQNode&) = delete;
    McsQNode(McsQNode&&) = delete;
    McsQNode& operator=(McsQNode&&) = delete;
};

/// Lightweight function-pointer-based update task used by the OPAL-inspired
/// hybrid lock to batch non-structural updates without full reader-writer stalls.
struct UpdateBatchTask {
    using ApplyFn = void (*)(void* node_payload, void* task_context) noexcept;

    ApplyFn apply_fn{nullptr};
    void* context{nullptr};
    Key target_key{kInvalidKey};
    Value new_value{0};

    [[nodiscard]] constexpr bool is_well_formed() const noexcept {
        return apply_fn != nullptr;
    }
};

// ---------------------------------------------------------------------------
// C++20 synchronization semantic concepts
// ---------------------------------------------------------------------------

template <typename LockT>
concept LockIdentifiable = requires(const LockT& lock) {
    { LockT::mode() } -> std::same_as<LockMode>;
    { LockT::capabilities() } -> std::same_as<LockCapabilities>;
    { lock.is_implemented() } -> std::same_as<bool>;
};

template <typename LockT>
concept SharedExclusiveLockable = LockIdentifiable<LockT> && requires {
    typename LockT::SharedGuard;
    typename LockT::ExclusiveGuard;
    requires !std::is_copy_constructible_v<typename LockT::SharedGuard>;
    requires !std::is_copy_assignable_v<typename LockT::SharedGuard>;
    requires !std::is_copy_constructible_v<typename LockT::ExclusiveGuard>;
    requires !std::is_copy_assignable_v<typename LockT::ExclusiveGuard>;
};

template <typename LockT>
concept OptimisticVersionLockable = LockIdentifiable<LockT> && requires(const LockT& lock, VersionToken token) {
    { lock.try_begin_read() } -> std::same_as<std::optional<VersionToken>>;
    { lock.validate_read(token) } -> std::same_as<bool>;
};

template <typename LockT>
concept McsQueueLockable = LockIdentifiable<LockT> && requires {
    typename LockT::McsGuard;
    requires !std::is_copy_constructible_v<typename LockT::McsGuard>;
    requires !std::is_copy_assignable_v<typename LockT::McsGuard>;
    requires !std::is_move_constructible_v<typename LockT::McsGuard>;
    requires std::constructible_from<typename LockT::McsGuard, LockT&, McsQNode&>;
};

template <typename LockT>
concept OperationAwareBatchLockable =
    OptimisticVersionLockable<LockT> &&
    requires(LockT& lock, const UpdateBatchTask& task) {
        typename LockT::SmoGuard;
        requires !std::is_copy_constructible_v<typename LockT::SmoGuard>;
        requires !std::is_copy_assignable_v<typename LockT::SmoGuard>;
        requires !std::is_move_constructible_v<typename LockT::SmoGuard>;
        requires std::constructible_from<typename LockT::SmoGuard, LockT&, McsQNode&>;
        { lock.try_submit_update(task) } -> std::same_as<bool>;
        { lock.flush_pending_updates() } -> std::same_as<std::size_t>;
    };

}  // namespace opallock
