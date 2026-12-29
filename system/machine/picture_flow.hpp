// SPDX-License-Identifier: MIT
#pragma once
// Which picture each field shows when the pictures between two of the game are on (IB17.6).
//
// The game shows each of its pictures for one field (60 per second) or for two (30). A picture between two of them
// exists only when the later one is ready, so it takes the first field of the later one, which then comes one field
// late. While the game gives a picture in every field, that field of delay is kept, so that none is skipped; after two
// seconds of it the window goes back to showing each picture at once.
#include <cstdint>

namespace ib::boot {

class PictureFlow {
public:
    enum class Show {
        Now,      // the picture that the game shows in this field
        Middle,   // the one between the picture before and this one
        Previous, // the picture before, which still has to be seen
    };
    // `picture` identifies what the game shows in this field (0: not known, such as a film or a picture that the
    // game changed by hand). `middleFrom` is the picture before it, when one between the two is ready, else 0.
    Show field(uint64_t picture, uint64_t middleFrom) {
        if (picture == 0) {
            *this = {};
            return Show::Now;
        }
        if (picture == last_) {
            ++fields_;
            steady_ = 0;
            late_ = false;
            return Show::Now;
        }
        const bool held = fields_ >= 2, follows = last_ != 0;
        const bool middle = follows && held && middleFrom == last_;
        last_ = picture;
        fields_ = 1;
        if (held || !follows) {
            steady_ = 0;
            late_ = middle;
            return middle ? Show::Middle : Show::Now;
        }
        if (late_ && ++steady_ >= kSteady) late_ = false;
        return late_ ? Show::Previous : Show::Now;
    }
    bool late() const { return late_; }
    void caughtUp() { late_ = false; } // the window showed what the game shows
    uint64_t picture() const { return last_; } // what the game shows

private:
    static constexpr uint32_t kSteady = 120;
    uint64_t last_ = 0;
    uint32_t fields_ = 0, steady_ = 0;
    bool late_ = false;
};

} // namespace ib::boot
