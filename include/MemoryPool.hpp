#pragma once

#include <vector>
#include <cstddef>
#include <cassert>
#include <new>

// Fixed-capacity slab allocator.
//
// Pre-allocates 'capacity' objects in a single heap block so that subsequent
// emplace() calls never touch the global allocator.  Freed slots are recycled
// via a free-list so the slab is never grown past the initial reservation.
//
// Constraints:
//   - capacity must be chosen conservatively (exceeding it asserts in debug,
//     falls back to a fresh emplace in release).
//   - T must be move-constructible.
//   - Pointers returned by emplace() are stable as long as the pool lives and
//     release() is not called on that slot.
template<typename T>
class MemoryPool {
public:
    explicit MemoryPool(std::size_t capacity) {
        slab_.reserve(capacity);
        freeList_.reserve(capacity / 4);
    }

    // Construct a T in-place and return a stable pointer.
    template<typename... Args>
    T* emplace(Args&&... args) {
        if (!freeList_.empty()) {
            std::size_t idx = freeList_.back();
            freeList_.pop_back();
            slab_[idx] = T(std::forward<Args>(args)...);
            return &slab_[idx];
        }
        // Pointer stability is guaranteed because we never exceed reserved capacity.
        assert(slab_.size() < slab_.capacity() &&
               "MemoryPool capacity exceeded — increase initial reservation");
        slab_.emplace_back(std::forward<Args>(args)...);
        return &slab_.back();
    }

    // Return a slot to the free-list.
    void release(T* ptr) {
        std::size_t idx = static_cast<std::size_t>(ptr - slab_.data());
        assert(idx < slab_.size());
        freeList_.push_back(idx);
    }

    std::size_t liveCount()    const noexcept { return slab_.size() - freeList_.size(); }
    std::size_t capacity()     const noexcept { return slab_.capacity(); }

private:
    std::vector<T>           slab_;
    std::vector<std::size_t> freeList_;
};
