#include "../include/ConversionSession.h"

#include <utility>

ConversionSession::ConversionSession(std::vector<SegmentSpec> segments,
                                     const SegmentCandidateSource& source) {
    if (segments.empty()) {
        return;
    }
    for (const SegmentSpec& spec : segments) {
        if (spec.reading.empty()) {
            return;  // 空の reading: Valid() が false の空のセッション
        }
    }
    segments_.reserve(segments.size());
    for (SegmentSpec& spec : segments) {
        Segment segment;
        segment.reading = std::move(spec.reading);
        segment.bestSurface = std::move(spec.bestSurface);
        // 全文節の候補一覧を、ここで作る(遅延しない)。
        segment.entries = source.Entries(segment.reading, segment.bestSurface);
        segment.selected = 0;
        segments_.push_back(std::move(segment));
    }
    focus_ = 0;
    valid_ = true;
}

bool ConversionSession::FocusPrevious() {
    if (!valid_ || focus_ == 0) {
        return false;
    }
    --focus_;
    return true;
}

bool ConversionSession::FocusNext() {
    if (!valid_ || focus_ + 1 >= segments_.size()) {
        return false;
    }
    ++focus_;
    return true;
}

bool ConversionSession::FocusFirst() {
    if (!valid_ || focus_ == 0) {
        return false;
    }
    focus_ = 0;
    return true;
}

bool ConversionSession::FocusLast() {
    if (!valid_ || segments_.empty() || focus_ + 1 >= segments_.size()) {
        return false;
    }
    focus_ = segments_.size() - 1;
    return true;
}

const std::vector<CandidateEntry>& ConversionSession::FocusedEntries() const {
    if (!valid_) {
        return noEntries_;
    }
    return segments_[focus_].entries;
}

size_t ConversionSession::FocusedSelectedIndex() const {
    if (!valid_) {
        return 0;
    }
    return segments_[focus_].selected;
}

bool ConversionSession::SelectInFocused(size_t index) {
    if (!valid_) {
        return false;
    }
    Segment& segment = segments_[focus_];
    if (index >= segment.entries.size()) {
        return false;
    }
    segment.selected = index;
    return true;
}

const std::string& ConversionSession::SurfaceOf(const Segment& segment) const {
    if (segment.entries.empty()) {
        return segment.reading;
    }
    return segment.entries[segment.selected].text;
}

std::vector<PreeditPart> ConversionSession::Preedit() const {
    std::vector<PreeditPart> parts;
    if (!valid_) {
        return parts;
    }
    parts.reserve(segments_.size());
    for (size_t i = 0; i < segments_.size(); ++i) {
        parts.push_back(PreeditPart{SurfaceOf(segments_[i]), i == focus_});
    }
    return parts;
}

size_t ConversionSession::FocusedStartByte() const {
    if (!valid_) {
        return 0;
    }
    size_t start = 0;
    for (size_t i = 0; i < focus_; ++i) {
        start += SurfaceOf(segments_[i]).size();
    }
    return start;
}

std::vector<CommittedSegment> ConversionSession::Result() const {
    std::vector<CommittedSegment> result;
    if (!valid_) {
        return result;
    }
    result.reserve(segments_.size());
    for (const Segment& segment : segments_) {
        const bool learnable =
            !segment.entries.empty() && segment.entries[segment.selected].learnable;
        CommittedSegment committed{segment.reading, SurfaceOf(segment), learnable};
        result.push_back(std::move(committed));
    }
    return result;
}

std::string ConversionSession::Reading() const {
    std::string reading;
    for (const Segment& segment : segments_) {
        reading += segment.reading;
    }
    return reading;
}
