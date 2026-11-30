#include "locks/mcs_lock.hpp"

#include <cstdint>
#include <thread>

namespace opallock {

McsLock::McsGuard::McsGuard(McsLock& lock, McsQNode& qnode) noexcept
    : lock_(&lock), qnode_(&qnode), owns_lock_(true) {
    lock_->lock(*qnode_);
}

McsLock::McsGuard::McsGuard(McsLock& lock, McsQNode& qnode, std::try_to_lock_t) noexcept
    : lock_(&lock), qnode_(&qnode), owns_lock_(lock_->try_lock(*qnode_)) {}

McsLock::McsGuard::~McsGuard() {
    if (owns_lock_ && lock_ != nullptr && qnode_ != nullptr) {
        unlock();
    }
}

void McsLock::McsGuard::unlock() noexcept {
    if (owns_lock_ && lock_ != nullptr && qnode_ != nullptr) {
        lock_->unlock(*qnode_);
        owns_lock_ = false;
    }
}

void McsLock::lock(McsQNode& qnode) noexcept {
    qnode.next.store(nullptr, std::memory_order_relaxed);
    qnode.locked.store(true, std::memory_order_relaxed);

    McsQNode* pred = tail_.exchange(&qnode, std::memory_order_acq_rel);
    if (pred != nullptr) {
        pred->next.store(&qnode, std::memory_order_release);
        std::uint32_t spins = 0;
        while (qnode.locked.load(std::memory_order_acquire)) {
            cpu_relax();
            if ((++spins & 0x3FFU) == 0U) {
                std::this_thread::yield();
            }
        }
    }
}

bool McsLock::try_lock(McsQNode& qnode) noexcept {
    qnode.next.store(nullptr, std::memory_order_relaxed);
    qnode.locked.store(false, std::memory_order_relaxed);

    McsQNode* expected = nullptr;
    return tail_.compare_exchange_strong(
        expected,
        &qnode,
        std::memory_order_acq_rel,
        std::memory_order_relaxed
    );
}

void McsLock::unlock(McsQNode& qnode) noexcept {
    McsQNode* succ = qnode.next.load(std::memory_order_acquire);
    if (succ == nullptr) {
        McsQNode* expected = &qnode;
        if (tail_.compare_exchange_strong(
                expected,
                nullptr,
                std::memory_order_release,
                std::memory_order_relaxed)) {
            return;
        }
        // A successor exchanged tail_ and has not yet linked itself into qnode.next.
        std::uint32_t spins = 0;
        do {
            cpu_relax();
            if ((++spins & 0x3FFU) == 0U) {
                std::this_thread::yield();
            }
            succ = qnode.next.load(std::memory_order_acquire);
        } while (succ == nullptr);
    }

    succ->locked.store(false, std::memory_order_release);
}

}  // namespace opallock
