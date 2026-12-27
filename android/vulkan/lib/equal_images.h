#pragma once
/* Two images that hold the same pixels except in a few rectangles (debug.prey.rdvk_decalmerge).  A copy of a whole
 * image makes the pair, every write to either image afterwards adds its rectangle, and a write of unknown extent ends
 * it.  Plain C++, no renderer types: tests/test_equal_images.py runs it against a model that keeps every pixel. */
#include <algorithm>
#include <cstdint>

namespace rdvk::equal_images {
struct Rect {   /* x1, y1 exclusive */
    int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool empty() const { return x0 >= x1 || y0 >= y1; }
    bool holds(const Rect& r) const { return r.empty() || (x0 <= r.x0 && y0 <= r.y0 && x1 >= r.x1 && y1 >= r.y1); }
    bool touches(const Rect& r) const { return !empty() && !r.empty() && x0 < r.x1 && r.x0 < x1 && y0 < r.y1 && r.y0 < y1; }
};

class Pair {
public:
    static constexpr uint32_t CAPACITY = 64;
    bool active() const { return a_ != nullptr; }
    bool has(const void* image) const { return image && (image == a_ || image == b_); }
    const void* first() const { return a_; }
    const void* other(const void* image) const { return image == a_ ? b_ : image == b_ ? a_ : nullptr; }
    uint32_t changed() const { return count_; }
    void reset() { a_ = b_ = nullptr; count_ = 0; }
    /* Every pixel of src was copied to dst. */
    void copied(const void* dst, const void* src) {
        reset();
        if (dst && src && dst != src) { a_ = dst; b_ = src; }
    }
    /* A write that may have changed any pixel. */
    void wrote(const void* image) { if (has(image)) reset(); }
    /* A write that changed no pixel outside r. */
    void wrote(const void* image, const Rect& r) {
        if (!has(image) || r.empty()) return;
        for (uint32_t i = 0; i < count_; ++i) if (rects_[i].holds(r)) return;
        if (count_ < CAPACITY) { rects_[count_++] = r; return; }
        Rect& last = rects_[CAPACITY - 1];   /* full: one rectangle around two */
        last = Rect{std::min(last.x0, r.x0), std::min(last.y0, r.y0), std::max(last.x1, r.x1), std::max(last.y1, r.y1)};
    }
    /* True: both images hold the same value in every pixel of r. */
    bool equal_in(const Rect& r) const {
        if (!active()) return false;
        for (uint32_t i = 0; i < count_; ++i) if (rects_[i].touches(r)) return false;
        return true;
    }

private:
    const void *a_ = nullptr, *b_ = nullptr;
    uint32_t count_ = 0;
    Rect rects_[CAPACITY];
};
}  // namespace rdvk::equal_images
