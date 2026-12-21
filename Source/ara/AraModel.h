#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "../core/Renderer.h"
#include "../core/Scale.h"
#include <atomic>
#include <functional>

struct SavedEdit { double start = 0; float off = 0, vib = 1, drift = 1, formant = 0, shift = 0; };

// Toàn bộ chỉnh sửa của một clip, dùng để lưu/đọc trong project
struct SavedState
{
    std::vector<double> splits, merges;
    std::vector<SavedEdit> edits;
    bool empty() const { return splits.empty() && merges.empty() && edits.empty(); }
};

// Thang âm đang chọn (UI ghi/đọc, lưu cùng trạng thái plugin)
struct ScaleSettings { std::atomic<int> key { 0 }, type { 0 };
                       Scale get() const { return Scale { key.load(), type.load() }; } };

// Vị trí playhead của host (processor ghi, UI đọc)
struct PlayheadInfo { std::atomic<double> timeSec { 0.0 }; std::atomic<bool> playing { false }; };

// Trạng thái chỉnh sửa của một audio modification, dùng chung giữa luồng UI, luồng nền và luồng audio.
struct EditState
{
    juce::SpinLock lock;                                  // chỉ giữ trong thời gian rất ngắn
    std::shared_ptr<const AudioData> original, rendered;  // rendered == nullptr: chưa sửa gì, phát bản gốc
    std::shared_ptr<const Analysis> base;                 // kết quả phân tích tự động
    std::shared_ptr<const Analysis> analysis;             // base + tách/gộp thủ công (danh sách note đang dùng)
    std::vector<double> splits, merges;                   // thao tác tách/gộp note của người dùng (giây)
    std::vector<float> offsets, vibs, drifts, formants, shifts; // mỗi note: dịch (nửa cung), hệ số vibrato, hệ số trôi chậm (1 = gốc), dịch formant (nửa cung)
    SavedState pending; bool hasPending = false;          // đọc từ archive, chờ phân tích xong

    struct Params { std::vector<float> offsets, vibs, drifts, formants, shifts; std::vector<double> splits, merges; };
    std::vector<Params> past, future;                     // undo / redo

    std::atomic<int>  editRevision { 0 }, uiRevision { 0 };
    std::atomic<bool> analysisStarted { false }, renderRunning { false };

    std::shared_ptr<const AudioData> playbackAudio()
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        return rendered ? rendered : original;
    }

    struct Snapshot
    {
        std::shared_ptr<const Analysis> analysis;
        std::shared_ptr<const AudioData> original;
        std::vector<float> offsets, vibs, drifts, formants, shifts;
    };
    Snapshot snapshot()
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        return { analysis, original, offsets, vibs, drifts, formants, shifts };
    }

    // Đặt kết quả phân tích mới (xoá lịch sử undo, giữ các thao tác tách/gộp theo thời gian).
    // Trả về true nếu có trạng thái đang chờ áp dụng (lấy bằng takePending()).
    bool setAnalysis (std::shared_ptr<const Analysis> an)
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        base = an;
        analysis = makeEffective();
        offsets.assign (analysis->notes.size(), 0.0f);
        vibs.assign (analysis->notes.size(), 1.0f);
        drifts.assign (analysis->notes.size(), 1.0f);
        formants.assign (analysis->notes.size(), 0.0f);
        shifts.assign (analysis->notes.size(), 0.0f);
        past.clear(); future.clear();
        return hasPending;
    }
    SavedState takePending()
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        hasPending = false; auto p = pending; pending = {}; return p;
    }

    // Áp dụng trạng thái đã lưu. Nếu chưa có phân tích thì để dành. Trả về true nếu đã áp dụng.
    bool applySaved (const SavedState& st)
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        if (! base) { pending = st; hasPending = true; return false; }
        splits = st.splits; merges = st.merges;
        analysis = makeEffective();
        offsets.assign (analysis->notes.size(), 0.0f);
        vibs.assign (analysis->notes.size(), 1.0f);
        drifts.assign (analysis->notes.size(), 1.0f);
        formants.assign (analysis->notes.size(), 0.0f);
        shifts.assign (analysis->notes.size(), 0.0f);
        for (auto& e : st.edits)
        {
            int best = -1; double bd = 0.05;
            for (size_t i = 0; i < analysis->notes.size(); ++i)
            {
                const double d = std::abs (analysis->notes[i].startSec - e.start);
                if (d < bd) { bd = d; best = (int) i; }
            }
            if (best >= 0) { offsets[(size_t) best] = e.off; vibs[(size_t) best] = e.vib; drifts[(size_t) best] = e.drift; formants[(size_t) best] = e.formant; shifts[(size_t) best] = e.shift; }
        }
        hasPending = false; pending = {};
        return true;
    }

    SavedState collect()
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        if (! base) return pending;
        SavedState r; r.splits = splits; r.merges = merges;
        for (size_t i = 0; i < offsets.size(); ++i)
            if (std::abs (offsets[i]) > 1e-3f || std::abs (vibs[i] - 1.0f) > 1e-3f || std::abs (drifts[i] - 1.0f) > 1e-3f || std::abs (formants[i]) > 1e-3f || std::abs (shifts[i]) > 1e-4f)
                r.edits.push_back ({ analysis->notes[i].startSec, offsets[i], vibs[i], drifts[i], formants[i], shifts[i] });
        return r;
    }

    void setNote (size_t i, float off, float vib, float drift, float formant)
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        if (i < offsets.size()) { offsets[i] = off; vibs[i] = vib; drifts[i] = drift; formants[i] = formant; }
    }

    // --- tách / gộp note thủ công (có undo). Trả về true nếu danh sách note thực sự đổi. ---
    bool splitAt (double t)
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        if (! base) return false;
        const Params before { offsets, vibs, drifts, formants, shifts, splits, merges };
        const size_t n = analysis->notes.size();
        splits.push_back (t);
        rebuildKeepingParams();
        if (analysis->notes.size() != n + 1) { restore (before); return false; }
        past.push_back (before); future.clear();
        return true;
    }

    bool mergeAt (double t)
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        if (! base) return false;
        const Params before { offsets, vibs, drifts, formants, shifts, splits, merges };
        const size_t n = analysis->notes.size();
        bool removed = false;
        for (size_t i = 0; i < splits.size(); ++i)     // ranh giới do người dùng tạo: chỉ cần bỏ điểm cắt
            if (std::abs (splits[i] - t) < 0.05) { splits.erase (splits.begin() + (long) i); removed = true; break; }
        if (! removed) merges.push_back (t);
        rebuildKeepingParams();
        if (analysis->notes.size() + 1 != n) { restore (before); return false; }
        past.push_back (before); future.clear();
        return true;
    }

    void setShift (size_t i, float v)
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        if (i < shifts.size()) shifts[i] = v;
    }

    void pushUndo()
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        past.push_back ({ offsets, vibs, drifts, formants, shifts, splits, merges });
        if (past.size() > 100) past.erase (past.begin());
        future.clear();
    }
    bool undo()
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        if (past.empty()) return false;
        future.push_back ({ offsets, vibs, drifts, formants, shifts, splits, merges });
        restore (past.back()); past.pop_back();
        return true;
    }
    bool redo()
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        if (future.empty()) return false;
        past.push_back ({ offsets, vibs, drifts, formants, shifts, splits, merges });
        restore (future.back()); future.pop_back();
        return true;
    }
    bool canUndo() { const juce::SpinLock::ScopedLockType sl (lock); return ! past.empty(); }
    bool canRedo() { const juce::SpinLock::ScopedLockType sl (lock); return ! future.empty(); }

private:
    // (gọi khi đã giữ lock)
    std::shared_ptr<const Analysis> makeEffective() const
    {
        auto eff = std::make_shared<Analysis> (*base);
        eff->notes = NoteSegmenter::applyManual (base->frames, base->notes, merges, splits);
        return eff;
    }
    void rebuildKeepingParams()
    {
        auto eff = makeEffective();
        offsets = NoteSegmenter::remap (analysis->notes, eff->notes, offsets, 0.0f);
        vibs    = NoteSegmenter::remap (analysis->notes, eff->notes, vibs, 1.0f);
        drifts  = NoteSegmenter::remap (analysis->notes, eff->notes, drifts, 1.0f);
        formants = NoteSegmenter::remap (analysis->notes, eff->notes, formants, 0.0f);
        shifts.assign (eff->notes.size(), 0.0f);      // tách/gộp note đặt lại timing (ranh giới đã đổi)
        analysis = eff;
    }
    void restore (const Params& p)
    {
        offsets = p.offsets; vibs = p.vibs; drifts = p.drifts; formants = p.formants; shifts = p.shifts; splits = p.splits; merges = p.merges;
        analysis = makeEffective();
        offsets.resize (analysis->notes.size(), 0.0f); vibs.resize (analysis->notes.size(), 1.0f);
        drifts.resize (analysis->notes.size(), 1.0f); formants.resize (analysis->notes.size(), 0.0f); shifts.resize (analysis->notes.size(), 0.0f);
    }
};

class MeluadyneAudioModification final : public juce::ARAAudioModification
{
public:
    MeluadyneAudioModification (juce::ARAAudioSource* audioSource,
                               ARA::ARAAudioModificationHostRef hostRef,
                               const juce::ARAAudioModification* optionalModificationToClone)
        : juce::ARAAudioModification (audioSource, hostRef, optionalModificationToClone)
    {
        if (optionalModificationToClone != nullptr)
        {
            auto& other = *static_cast<const MeluadyneAudioModification*> (optionalModificationToClone)->state;
            const juce::SpinLock::ScopedLockType a (other.lock);
            const juce::SpinLock::ScopedLockType b (state->lock);
            state->original = other.original;   state->rendered = other.rendered;
            state->base     = other.base;       state->analysis = other.analysis;
            state->splits   = other.splits;     state->merges   = other.merges;
            state->offsets  = other.offsets;    state->vibs     = other.vibs;       state->drifts   = other.drifts;     state->formants = other.formants; state->shifts = other.shifts;
            state->pending  = other.pending;    state->hasPending = other.hasPending;
            state->analysisStarted = other.analysis != nullptr;
        }
    }

    ~MeluadyneAudioModification() override { *alive = false; }

    std::shared_ptr<EditState> state = std::make_shared<EditState>();
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    std::function<void()> requestRender, requestAnalysis;   // do document controller gán (luồng UI)

    void commitEdit() { state->uiRevision++; if (requestRender) requestRender(); }
};

// Gửi thông báo "mẫu âm thanh đã đổi" cho host (luồng UI)
inline void notifySamplesChanged (MeluadyneAudioModification& m)
{
    m.notifyContentChanged (juce::ARAContentUpdateScopes::samplesAreAffected(), true);
    for (auto* r : m.getPlaybackRegions())
        r->notifyContentChanged (juce::ARAContentUpdateScopes::samplesAreAffected(), true);
}
