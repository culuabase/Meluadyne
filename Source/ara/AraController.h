#pragma once
#include "AraModel.h"

struct ProcessingLockInterface
{
    virtual ~ProcessingLockInterface() = default;
    virtual juce::ScopedTryReadLock getProcessingLock() = 0;
};

//==============================================================================
class MeluadynePlaybackRenderer final : public juce::ARAPlaybackRenderer
{
public:
    MeluadynePlaybackRenderer (ARA::PlugIn::DocumentController* dc, ProcessingLockInterface& li)
        : juce::ARAPlaybackRenderer (dc), lockInterface (li) {}

    void prepareToPlay (double sr, int, int, juce::AudioProcessor::ProcessingPrecision, AlwaysNonRealtime) override
    {
        sampleRate = sr;
    }

    // Phát audio đã xử lý (hoặc bản gốc nếu chưa sửa) từ bộ nhớ: không đọc host, không cấp phát trong luồng audio.
    bool processBlock (juce::AudioBuffer<float>& buffer, juce::AudioProcessor::Realtime,
                       const juce::AudioPlayHead::PositionInfo& pos) noexcept override
    {
        buffer.clear();
        const auto lock = lockInterface.getProcessingLock();
        if (! lock.isLocked() || ! pos.getIsPlaying()) return true;

        const int n = buffer.getNumSamples();
        const auto block = juce::Range<juce::int64>::withStartAndLength (pos.getTimeInSamples().orFallback (0), n);

        for (auto* region : getPlaybackRegions())
        {
            const auto pbRange = region->getSampleRange (sampleRate, juce::ARAPlaybackRegion::IncludeHeadAndTail::no);
            const auto range = block.getIntersectionWith (pbRange);
            if (range.isEmpty()) continue;

            auto* mod = region->getAudioModification<MeluadyneAudioModification>();
            auto audio = mod->state->playbackAudio();
            if (audio == nullptr || audio->ch.empty()) continue;       // chưa đọc xong: im lặng tạm thời

            const double ratio = mod->getAudioSource()->getSampleRate() / sampleRate;
            const double startInMod = (double) region->getStartInAudioModificationSamples();
            const juce::int64 nsrc = audio->numSamples();

            for (int c = 0; c < buffer.getNumChannels(); ++c)
            {
                const auto& src = audio->ch[(size_t) std::min (c, (int) audio->ch.size() - 1)];
                float* dst = buffer.getWritePointer (c);
                for (juce::int64 s = range.getStart(); s < range.getEnd(); ++s)
                {
                    const double p = startInMod + (double) (s - pbRange.getStart()) * ratio;
                    const juce::int64 i0 = (juce::int64) std::floor (p);
                    if (i0 < 0 || i0 >= nsrc) continue;
                    const float a = src[(size_t) i0], b = i0 + 1 < nsrc ? src[(size_t) i0 + 1] : a;
                    dst[s - block.getStart()] += a + (b - a) * (float) (p - (double) i0);
                }
            }
        }
        return true;
    }
    using juce::ARAPlaybackRenderer::processBlock;

private:
    ProcessingLockInterface& lockInterface;
    double sampleRate = 48000.0;
};

//==============================================================================
class MeluadyneController final : public juce::ARADocumentControllerSpecialisation,
                                 private ProcessingLockInterface
{
public:
    using juce::ARADocumentControllerSpecialisation::ARADocumentControllerSpecialisation;
    ~MeluadyneController() override { pool.removeAllJobs (true, 10000); }

protected:
    void willBeginEditing (juce::ARADocument*) override { processBlockLock.enterWrite(); }
    void didEndEditing (juce::ARADocument*) override    { processBlockLock.exitWrite(); }

    juce::ARAAudioModification* doCreateAudioModification (juce::ARAAudioSource* audioSource,
                                                           ARA::ARAAudioModificationHostRef hostRef,
                                                           const juce::ARAAudioModification* clone) noexcept override
    {
        auto* mod = new MeluadyneAudioModification (audioSource, hostRef, clone);
        mod->requestRender   = [this, mod] { scheduleRender (*mod); };
        mod->requestAnalysis = [this, mod, audioSource] { startAnalysis (*mod, *audioSource, true); };
        return mod;
    }

    juce::ARAPlaybackRenderer* doCreatePlaybackRenderer() noexcept override
    {
        return new MeluadynePlaybackRenderer (getDocumentController(), *this);
    }

    // --- lưu / đọc các chỉnh sửa trong project Cubase ---
    bool doStoreObjectsToStream (juce::ARAOutputStream& output, const juce::ARAStoreObjectsFilter* filter) noexcept override
    {
        const auto& mods = filter->getAudioModificationsToStore<MeluadyneAudioModification>();
        if (! output.writeInt64 ((juce::int64) mods.size())) return false;
        for (auto* m : mods)
        {
            if (! output.writeString (m->getPersistentID())) return false;
            const auto st = m->state->collect();
            if (! output.writeInt64 ((juce::int64) st.splits.size())) return false;
            for (double t : st.splits) if (! output.writeDouble (t)) return false;
            if (! output.writeInt64 ((juce::int64) st.merges.size())) return false;
            for (double t : st.merges) if (! output.writeDouble (t)) return false;
            if (! output.writeInt64 ((juce::int64) st.edits.size())) return false;
            for (auto& e : st.edits)
                if (! output.writeDouble (e.start) || ! output.writeFloat (e.off) || ! output.writeFloat (e.vib) || ! output.writeFloat (e.drift) || ! output.writeFloat (e.formant) || ! output.writeFloat (e.shift)) return false;
        }
        return true;
    }

    bool doRestoreObjectsFromStream (juce::ARAInputStream& input, const juce::ARARestoreObjectsFilter* filter) noexcept override
    {
        const auto numMods = input.readInt64();
        for (juce::int64 i = 0; i < numMods && ! input.failed(); ++i)
        {
            const juce::String id = input.readString();
            SavedState st;
            auto numS = input.readInt64();
            for (juce::int64 k = 0; k < numS && ! input.failed(); ++k) st.splits.push_back (input.readDouble());
            auto numM = input.readInt64();
            for (juce::int64 k = 0; k < numM && ! input.failed(); ++k) st.merges.push_back (input.readDouble());
            auto numEdits = input.readInt64();
            for (juce::int64 k = 0; k < numEdits && ! input.failed(); ++k)
            {
                SavedEdit e;
                e.start = input.readDouble(); e.off = input.readFloat(); e.vib = input.readFloat(); e.drift = input.readFloat(); e.formant = input.readFloat(); e.shift = input.readFloat();
                st.edits.push_back (e);
            }
            if (auto* mod = filter->getAudioModificationToRestoreStateWithID<MeluadyneAudioModification> (id.getCharPointer()))
                if (mod->state->applySaved (st)) { mod->state->uiRevision++; scheduleRender (*mod); }
        }
        return ! input.failed();
    }

private:
    // Nghe sự kiện của audio source: đọc + phân tích ngay khi host cho phép truy cập mẫu
    void didEnableAudioSourceSamplesAccess (juce::ARAAudioSource* source, bool enable) override
    {
        if (! enable) return;
        for (auto* m : source->getAudioModifications<MeluadyneAudioModification>())
            startAnalysis (*m, *source, false);
    }
    void didAddAudioModificationToAudioSource (juce::ARAAudioSource* source, juce::ARAAudioModification* m) override
    {
        if (source->isSampleAccessEnabled())
            startAnalysis (*static_cast<MeluadyneAudioModification*> (m), *source, false);
    }

    void startAnalysis (MeluadyneAudioModification& mod, juce::ARAAudioSource& src, bool force)
    {
        auto st = mod.state;
        if (force) { st->analysisStarted = false; }
        if (st->analysisStarted.exchange (true)) return;
        if (! src.isSampleAccessEnabled() || src.getSampleCount() <= 0) { st->analysisStarted = false; return; }

        auto reader = std::make_shared<juce::ARAAudioSourceReader> (&src);   // tạo ở luồng UI, huỷ ở luồng UI
        const juce::int64 len = src.getSampleCount();
        const int nch = std::min (2, src.getChannelCount());
        const double sr = src.getSampleRate();
        auto alive = mod.alive; auto* modPtr = &mod;

        pool.addJob ([st, reader, len, nch, sr, alive, modPtr]
        {
            auto data = std::make_shared<AudioData>();
            data->sr = sr; data->ch.assign ((size_t) nch, std::vector<float> ((size_t) len));
            juce::AudioBuffer<float> buf (nch, 16384);
            bool ok = true;
            for (juce::int64 pos = 0; pos < len && ok; pos += 16384)
            {
                const int n = (int) std::min<juce::int64> (16384, len - pos);
                ok = reader->read (&buf, 0, n, pos, true, true);
                if (ok) for (int c = 0; c < nch; ++c)
                    std::copy (buf.getReadPointer (c), buf.getReadPointer (c) + n, data->ch[(size_t) c].begin() + (long) pos);
            }
            if (! ok) { st->analysisStarted = false; }
            else
            {
                { const juce::SpinLock::ScopedLockType sl (st->lock); st->original = data; st->rendered.reset(); }
                st->uiRevision++;

                static std::atomic<int> nextId { 1 };
                auto an0 = Renderer::analyze (*data); an0.id = nextId++;
                auto an = std::make_shared<const Analysis> (std::move (an0));
                if (st->setAnalysis (an)) st->applySaved (st->takePending());

                auto snap = st->snapshot();
                const bool any = Renderer::isEdited (snap.offsets, snap.vibs, snap.drifts, snap.formants, snap.shifts);
                if (any)
                {
                    auto r = std::make_shared<const AudioData> (Renderer::render (*data, *an, snap.offsets, snap.vibs, snap.drifts, snap.formants, snap.shifts));
                    const juce::SpinLock::ScopedLockType sl (st->lock); st->rendered = r;
                }
                st->uiRevision++;
                juce::MessageManager::callAsync ([alive, modPtr, any, reader]
                {
                    if (*alive && any) notifySamplesChanged (*modPtr);
                });
                return;
            }
            juce::MessageManager::callAsync ([reader] {});   // giữ reader sống tới luồng UI rồi huỷ ở đó
        });
    }

    void scheduleRender (MeluadyneAudioModification& mod)
    {
        auto st = mod.state; auto alive = mod.alive; auto* modPtr = &mod;
        st->editRevision++;
        if (st->renderRunning.exchange (true)) return;

        pool.addJob ([st, alive, modPtr]
        {
            for (;;)
            {
                int rev;
                do
                {
                    rev = st->editRevision.load();
                    std::shared_ptr<const AudioData> orig; std::shared_ptr<const Analysis> an; std::vector<float> offs, vibs, drifts, fmts, shfs;
                    { const juce::SpinLock::ScopedLockType sl (st->lock); orig = st->original; an = st->analysis; offs = st->offsets; vibs = st->vibs; drifts = st->drifts; fmts = st->formants; shfs = st->shifts; }
                    if (! orig || ! an) break;
                    std::shared_ptr<const AudioData> r;
                    if (Renderer::isEdited (offs, vibs, drifts, fmts, shfs)) r = std::make_shared<const AudioData> (Renderer::render (*orig, *an, offs, vibs, drifts, fmts, shfs));
                    { const juce::SpinLock::ScopedLockType sl (st->lock); st->rendered = r; }
                    st->uiRevision++;
                } while (rev != st->editRevision.load());

                st->renderRunning = false;
                if (rev == st->editRevision.load() || st->renderRunning.exchange (true)) break;
            }
            juce::MessageManager::callAsync ([alive, modPtr] { if (*alive) notifySamplesChanged (*modPtr); });
        });
    }

    juce::ScopedTryReadLock getProcessingLock() override { return juce::ScopedTryReadLock { processBlockLock }; }

    juce::ReadWriteLock processBlockLock;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withNumberOfThreads (1) };
};
