#include "locks/versioned_lock.hpp"

namespace opallock {

VersionedLock::WriteGuard::WriteGuard(VersionedLock& lock)
    : lock_(&lock), owns_lock_(true) {
    lock_->fallback_mutex_.lock();
    entry_version_ = lock_->version_.load(std::memory_order_relaxed);
    lock_->version_.store(entry_version_ + 1ULL, std::memory_order_release);
    // Ensure subsequent atomic payload stores cannot be reordered before the odd version store.
    std::atomic_thread_fence(std::memory_order_seq_cst);
}

VersionedLock::WriteGuard::WriteGuard(VersionedLock& lock, std::try_to_lock_t) noexcept
    : lock_(&lock), owns_lock_(lock_->fallback_mutex_.try_lock()) {
    if (owns_lock_) {
        entry_version_ = lock_->version_.load(std::memory_order_relaxed);
        lock_->version_.store(entry_version_ + 1ULL, std::memory_order_release);
        std::atomic_thread_fence(std::memory_order_seq_cst);
    }
}

VersionedLock::WriteGuard::~WriteGuard() {
    if (owns_lock_ && lock_ != nullptr) {
        unlock();
    }
}

void VersionedLock::WriteGuard::unlock() noexcept {
    if (owns_lock_ && lock_ != nullptr) {
        lock_->version_.store(entry_version_ + 2ULL, std::memory_order_release);
        lock_->fallback_mutex_.unlock();
        owns_lock_ = false;
    }
}

VersionedLock::FallbackReadGuard::FallbackReadGuard(const VersionedLock& lock)
    : lock_(&lock), owns_lock_(true) {
    lock_->fallback_mutex_.lock_shared();
}

VersionedLock::FallbackReadGuard::~FallbackReadGuard() {
    if (owns_lock_ && lock_ != nullptr) {
        unlock();
    }
}

void VersionedLock::FallbackReadGuard::unlock() noexcept {
    if (owns_lock_ && lock_ != nullptr) {
        lock_->fallback_mutex_.unlock_shared();
        owns_lock_ = false;
    }
}

std::optional<VersionToken> VersionedLock::try_begin_read() const noexcept {
    const std::uint64_t v = version_.load(std::memory_order_acquire);
    if ((v & 1ULL) != 0ULL) {
        return std::nullopt;
    }
    return VersionToken{v};
}

bool VersionedLock::validate_read(VersionToken token) const noexcept {
    if (!token.is_quiescent()) {
        return false;
    }
    std::atomic_thread_fence(std::memory_order_acquire);
    const std::uint64_t current = version_.load(std::memory_order_relaxed);
    return current == token.version;
}

std::uint64_t VersionedLock::current_version() const noexcept {
    return version_.load(std::memory_order_acquire);
}

}  // namespace opallock
