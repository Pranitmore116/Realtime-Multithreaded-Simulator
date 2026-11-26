#include "locks/rw_lock.hpp"

namespace opallock {

RwLock::SharedGuard::SharedGuard(const RwLock& lock)
    : lock_(&lock), owns_lock_(true) {
    lock_->mutex_.lock_shared();
}

RwLock::SharedGuard::SharedGuard(const RwLock& lock, std::try_to_lock_t) noexcept
    : lock_(&lock), owns_lock_(lock_->mutex_.try_lock_shared()) {}

RwLock::SharedGuard::~SharedGuard() {
    if (owns_lock_ && lock_ != nullptr) {
        unlock();
    }
}

void RwLock::SharedGuard::unlock() noexcept {
    if (owns_lock_ && lock_ != nullptr) {
        lock_->mutex_.unlock_shared();
        owns_lock_ = false;
    }
}

RwLock::ExclusiveGuard::ExclusiveGuard(RwLock& lock)
    : lock_(&lock), owns_lock_(true) {
    lock_->mutex_.lock();
}

RwLock::ExclusiveGuard::ExclusiveGuard(RwLock& lock, std::try_to_lock_t) noexcept
    : lock_(&lock), owns_lock_(lock_->mutex_.try_lock()) {}

RwLock::ExclusiveGuard::~ExclusiveGuard() {
    if (owns_lock_ && lock_ != nullptr) {
        unlock();
    }
}

void RwLock::ExclusiveGuard::unlock() noexcept {
    if (owns_lock_ && lock_ != nullptr) {
        lock_->mutex_.unlock();
        owns_lock_ = false;
    }
}

}  // namespace opallock
