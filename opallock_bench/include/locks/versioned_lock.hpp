#pragma once

#include "locks/index_lock.hpp"

#include <atomic>
#include <optional>
#include <stdexcept>

namespace opallock {

/// Conventional optimistic version-based lock baseline (Optimistic Lock Coupling style).
///
/// Readers never acquire mutual exclusion; instead they sample an even version
/// token via try_begin_read(), speculatively inspect node state, and confirm
/// consistency with validate_read(). Writers serialize via WriteGuard.
///
/// Phase 1 Status: Interface stub only.
class VersionedLock {
public:
    class WriteGuard {
    public:
        explicit WriteGuard(VersionedLock& lock) : lock_(&lock) {
            if (!lock_->is_implemented()) {
                throw std::logic_error("VersionedLock::WriteGuard is not implemented in Phase 1 foundation");
            }
            // TODO(Phase 2): Acquire exclusive writer bit and increment version to odd.
            owns_lock_ = true;
        }

        ~WriteGuard() {
            if (owns_lock_ && lock_ != nullptr) {
                unlock();
            }
        }

        WriteGuard(const WriteGuard&) = delete;
        WriteGuard& operator=(const WriteGuard&) = delete;
        WriteGuard(WriteGuard&&) = delete;
        WriteGuard& operator=(WriteGuard&&) = delete;

        void unlock() noexcept {
            if (owns_lock_ && lock_ != nullptr) {
                // TODO(Phase 2): Increment version to even and clear writer bit with release semantics.
                owns_lock_ = false;
            }
        }

        [[nodiscard]] bool owns_lock() const noexcept { return owns_lock_; }

    private:
        VersionedLock* lock_{nullptr};
        bool owns_lock_{false};
    };

    VersionedLock() noexcept = default;
    ~VersionedLock() = default;

    VersionedLock(const VersionedLock&) = delete;
    VersionedLock& operator=(const VersionedLock&) = delete;
    VersionedLock(VersionedLock&&) = delete;
    VersionedLock& operator=(VersionedLock&&) = delete;

    [[nodiscard]] static constexpr LockMode mode() noexcept {
        return LockMode::OptimisticVersion;
    }

    [[nodiscard]] static constexpr LockCapabilities capabilities() noexcept {
        return LockCapabilities{
            .mode = LockMode::OptimisticVersion,
            .provenance = LockProvenance::ConventionalBaseline,
            .supports_shared_reads = false,
            .supports_optimistic_reads = true,
            .supports_batched_updates = false,
            .uses_mcs_smo_queue = false,
            .status = ImplementationStatus::StubOnly,
        };
    }

    [[nodiscard]] bool is_implemented() const noexcept {
        return false;
    }

    [[nodiscard]] std::optional<VersionToken> try_begin_read() const noexcept {
        // TODO(Phase 2): Load atomic version word with acquire fence; return nullopt if odd/locked.
        return std::nullopt;
    }

    [[nodiscard]] bool validate_read(VersionToken token) const noexcept {
        // TODO(Phase 2): Issue acquire fence and compare current version == token.version.
        (void)token;
        return false;
    }

private:
    std::atomic<std::uint64_t> version_{0};
};

static_assert(OptimisticVersionLockable<VersionedLock>);

}  // namespace opallock
