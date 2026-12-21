#pragma once
#include "AraController.h"
#include <set>

namespace pl
{
    // Bảng màu riêng của Meluadyne
    const juce::Colour bg        { 0xff101319 };
    const juce::Colour rowWhite  { 0xff171b23 };
    const juce::Colour rowBlack  { 0xff13161d };
    const juce::Colour gridLine  { 0xff222733 };
    const juce::Colour cLine     { 0xff343c4d };
    const juce::Colour ruler     { 0xff191d26 };
    const juce::Colour rulerText { 0xff8a93a6 };
    const juce::Colour blobIn    { 0xff19b3a6 };   // đúng nốt
    const juce::Colour blobOff   { 0xfff2a03d };   // lệch cents
    const juce::Colour playhead  { 0xffff5c7a };
    const juce::Colour accent    { 0xff7c8cff };
}

enum class Tool { Pitch, Vibrato, Drift, Formant, Time, Split, Hand };

// Piano-roll: note dạng khối trên lưới nốt, dạng sóng trong khối, công cụ Pitch / Vibrato / Drift / Formant / Timing / Cắt-Gộp / Tay.
class RollView final : public juce::Component, private juce::Timer, private juce::ARAEditorView::Listener
{
public:
    RollView (juce::ARAEditorView& v, PlayheadInfo* ph, ScaleSettings* sc) : view (v), playheadInfo (ph), scaleSettings (sc)
    {
        view.addListener (this); startTimerHz (30); setWantsKeyboardFocus (true);
    }
    ~RollView() override { view.removeListener (this); stopTimer(); }

    std::function<void (Tool)> onToolChanged;
    void setTool (Tool t) { tool = t; updateCursor(); if (onToolChanged) onToolChanged (t); }
    Tool getTool() const { return tool; }

    //========== thao tác cho thanh công cụ ==========
    void undo()  { if (auto* m = currentMod()) if (m->state->undo()) { m->commitEdit(); repaint(); } }
    void redo()  { if (auto* m = currentMod()) if (m->state->redo()) { m->commitEdit(); repaint(); } }
    void correctSelected (float strength) { correct (strength, true); }
    void correctAll (float strength)      { correct (strength, false); }
    void resetSelected() { resetNotes (true); }
    void resetAll()      { resetNotes (false); }
    void reanalyze()     { if (auto* m = currentMod()) if (m->requestAnalysis) m->requestAnalysis(); }

    juce::String statusText()
    {
        auto* m = currentMod();
        if (! m) return "Chưa chọn clip";
        auto s = m->state->snapshot();
        if (! s.analysis) return s.original ? "Đang phân tích..." : "Đang đọc audio từ Cubase...";
        int edited = 0; for (size_t i = 0; i < s.offsets.size(); ++i) edited += std::abs (s.offsets[i]) > 1e-3f || std::abs (s.vibs[i] - 1.0f) > 1e-3f || std::abs (s.drifts[i] - 1.0f) > 1e-3f || std::abs (s.formants[i]) > 1e-3f || std::abs (s.shifts[i]) > 1e-4f;
        juce::String t = juce::String ((int) s.analysis->notes.size()) + " note, " + juce::String (edited) + " đã sửa";
        if (selected.size() == 1)
        {
            const int i = *selected.begin();
            if (i < (int) s.offsets.size())
            {
                const float target = s.analysis->notes[(size_t) i].medianMidi + s.offsets[(size_t) i];
                const int row = (int) std::lround (target);
                t += "  |  " + noteName (row) + " " + juce::String ((int) std::round ((target - (float) row) * 100.0f)) + "c  vibrato " + juce::String ((int) std::round (s.vibs[(size_t) i] * 100.0f)) + "%  drift " + juce::String ((int) std::round (s.drifts[(size_t) i] * 100.0f)) + "%  formant " + (s.formants[(size_t) i] >= 0 ? "+" : "") + juce::String (s.formants[(size_t) i], 1);
            }
        }
        else if (selected.size() > 1) t += "  |  chọn " + juce::String ((int) selected.size()) + " note";
        if (! currentScale().isChromatic()) t += "  |  " + juce::String (Scale::keyName (currentScale().key)) + " " + Scale::types()[(size_t) currentScale().type].name;
        if (m->state->renderRunning.load()) t += "  — đang render...";
        return t;
    }
    bool canUndo() { auto* m = currentMod(); return m && m->state->canUndo(); }
    bool canRedo() { auto* m = currentMod(); return m && m->state->canRedo(); }

    //========== vẽ ==========
    void paint (juce::Graphics& g) override
    {
        g.fillAll (pl::bg);
        auto* mod = currentMod();
        if (! mod) { msg (g, "Chọn một clip audio trong Cubase (Audio Extension > Meluadyne ARA)"); return; }
        auto snap = takeSnap (*mod);
        if (! snap.analysis) { msg (g, statusText()); return; }
        const auto& an = *snap.analysis;
        if (an.notes.empty()) { msg (g, "Không tìm thấy note nào (clip không có giọng/nhạc đơn âm?)"); return; }

        const auto area = rollArea();
        syncRange (an, snap.offsets, area);
        const float rowH = rowPx;
        auto yOfRow = [&] (int m) { return rowTopY (m); };
        auto yOf = [&] (float midi) { return (float) area.getY() + (visTop - midi) * rowPx; };
        const int mLo = (int) std::floor (visTop - (float) area.getHeight() / rowPx - 0.5f), mHi = (int) std::ceil (visTop + 0.5f);

        const Scale sc = currentScale();

        // hàng nốt + phím đàn (cắt theo vùng cuộn)
        {
        juce::Graphics::ScopedSaveState rowsState (g);
        g.reduceClipRegion (juce::Rectangle<int> (area.getX() - keyW, area.getY(), area.getWidth() + keyW, area.getHeight()));
        for (int m = mLo; m <= mHi; ++m)
        {
            const bool black = juce::String ("010100101010")[((m % 12) + 12) % 12] == '1';
            auto row = juce::Rectangle<float> ((float) area.getX(), yOfRow (m), (float) area.getWidth(), rowH);
            const bool inScale = sc.contains (m);
            g.setColour (sc.isChromatic() ? (black ? pl::rowBlack : pl::rowWhite) : (inScale ? juce::Colour (0xff1e2532) : juce::Colour (0xff0d0f14)));
            g.fillRect (row);
            g.setColour (m % 12 == 0 ? pl::cLine : pl::gridLine); g.drawHorizontalLine ((int) row.getBottom(), row.getX(), row.getRight());
            auto k = juce::Rectangle<float> ((float) area.getX() - keyW, row.getY(), (float) keyW, rowH);
            g.setColour (black ? juce::Colour (0xff0b0d11) : juce::Colour (0xffd9dde6)); g.fillRect (k.reduced (0, 0.5f));
            if (m % 12 == 0 && rowH > 6)
            { g.setColour (juce::Colours::black); g.setFont (juce::FontOptions (std::min (12.0f, rowH)));
              g.drawText (noteName (m), k.toNearestInt().reduced (4, 0), juce::Justification::centredRight); }
        }
        }

        // thước thời gian
        auto rul = juce::Rectangle<int> (area.getX() - keyW, area.getY() - rulerH, area.getWidth() + keyW, rulerH);
        g.setColour (pl::ruler); g.fillRect (rul);
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (juce::Rectangle<int> (area.getX(), rul.getY(), area.getWidth(), rulerH + area.getHeight()));
            const double steps[] = { 0.05, 0.1, 0.25, 0.5, 1, 2, 5, 10, 15, 30, 60, 120 };
            double step = 120; for (double s : steps) if (s * pxPerSec >= 80) { step = s; break; }
            g.setFont (juce::FontOptions (11.0f));
            for (double t = std::floor (scrollSec / step) * step; xOf (area, (float) t) < (float) area.getRight(); t += step)
            {
                const int x = (int) xOf (area, (float) t);
                g.setColour (pl::rulerText.withAlpha (0.5f)); g.drawVerticalLine (x, (float) rul.getBottom() - 7, (float) rul.getBottom());
                g.setColour (juce::Colours::white.withAlpha (0.05f)); g.drawVerticalLine (x, (float) area.getY(), (float) area.getBottom());
                g.setColour (pl::rulerText); g.drawText (timeLabel (t, step), x + 3, rul.getY() + 2, 60, 12, juce::Justification::left);
            }
        }

        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (area);

        // đường pitch gốc (mờ)
        juce::Path orig; bool pen = false;
        for (auto& f : an.frames)
        {
            if (! f.voiced()) { pen = false; continue; }
            const float x = xOf (area, f.timeSec), y = yOf (f.midi);
            if (! pen) { orig.startNewSubPath (x, y); pen = true; } else orig.lineTo (x, y);
        }
        g.setColour (juce::Colours::white.withAlpha (0.18f)); g.strokePath (orig, juce::PathStrokeType (1.0f));

        // các khối note
        for (size_t i = 0; i < an.notes.size(); ++i)
        {
            const auto& n = an.notes[i];
            const float off = snap.offsets[i], vib = snap.vibs[i], drift = snap.drifts[i], fmt = snap.formants[i];
            auto r = blobRect (n, off, area, rowH);
            if (r.getRight() < (float) area.getX() || r.getX() > (float) area.getRight()) continue;
            const float target = n.medianMidi + off;
            const int row = (int) std::lround (target);
            const float cents = (target - (float) row) * 100.0f;
            const bool sel = selected.count ((int) i) > 0;

            if (std::abs (off) > 1e-3f)   // bóng ở vị trí gốc
            {
                g.setColour (juce::Colours::white.withAlpha (0.22f));
                g.drawRoundedRectangle (blobRect (n, 0.0f, area, rowH), 6.0f, 1.0f);
            }
            const float dev = std::min (1.0f, std::abs (cents) / 50.0f);
            const auto base = pl::blobIn.interpolatedWith (pl::blobOff, dev);
            const float rad = std::min (7.0f, r.getHeight() * 0.5f);
            g.setGradientFill (juce::ColourGradient (base.brighter (0.25f).withAlpha (0.95f), 0, r.getY(), base.darker (0.35f).withAlpha (0.95f), 0, r.getBottom(), false));
            g.fillRoundedRectangle (r, rad);

            if (snap.original) drawWave (g, *snap.original, an.peak, n, r, area);

            // đường pitch đã sửa
            juce::Path p; bool b = false;
            const auto slowDev = NoteSegmenter::slowDeviation (an.frames, n, an.frames.size() > 1 ? an.frames[1].timeSec - an.frames[0].timeSec : 0.01f);
            for (int f = n.startFrame; f < n.endFrame; ++f)
            {
                const float dev = an.frames[(size_t) f].midi - n.medianMidi, ds = slowDev[(size_t) (f - n.startFrame)];
                const float midi = n.medianMidi + off + drift * ds + vib * (dev - ds);
                const float x = xOf (area, (float) warpCache.toDst (an.frames[(size_t) f].timeSec)), y = yOf (midi);
                if (! b) { p.startNewSubPath (x, y); b = true; } else p.lineTo (x, y);
            }
            g.setColour (juce::Colours::white.withAlpha (0.95f)); g.strokePath (p, juce::PathStrokeType (1.3f));

            g.setColour (sel ? juce::Colours::white : juce::Colours::black.withAlpha (0.35f));
            g.drawRoundedRectangle (r, rad, sel ? 2.0f : 1.0f);

            if (r.getWidth() > 60 && rowH > 12)
            {
                g.setColour (juce::Colours::black.withAlpha (0.75f)); g.setFont (juce::FontOptions (std::min (11.0f, rowH - 3.0f)));
                g.drawText (noteName (row) + " " + (cents >= 0 ? "+" : "") + juce::String ((int) std::round (cents)) + "c"
                                + (std::abs (vib - 1.0f) > 1e-3f ? "  ~" + juce::String ((int) std::round (vib * 100)) + "%" : juce::String())
                                + (std::abs (drift - 1.0f) > 1e-3f ? "  d" + juce::String ((int) std::round (drift * 100)) + "%" : juce::String())
                                + (std::abs (fmt) > 1e-3f ? "  f" + juce::String (fmt, 1) : juce::String()),
                            r.toNearestInt().reduced (6, 0), juce::Justification::centredLeft);
            }
        }

        // vùng chọn kéo
        if (mode == Mode::Marquee)
        {
            g.setColour (pl::accent.withAlpha (0.15f)); g.fillRect (marquee);
            g.setColour (pl::accent); g.drawRect (marquee, 1);
        }

        // hướng dẫn công cụ Cắt/Gộp
        if (tool == Tool::Time && hoverPos.x >= 0)
        {
            const int bnd = boundaryAt (an, snap.offsets, hoverPos);
            if (bnd >= 0)
            {
                const auto& A = an.notes[(size_t) bnd]; const auto& B = an.notes[(size_t) bnd + 1];
                const float x0 = xOf (area, (float) warpCache.toDst (A.endSec)), x1 = xOf (area, (float) warpCache.toDst (B.startSec));
                g.setColour (pl::accent.withAlpha (0.35f)); g.fillRect (juce::Rectangle<float> (x0 - 4, (float) area.getY(), std::max (8.0f, x1 - x0 + 8), (float) area.getHeight()));
                g.setColour (pl::accent); g.setFont (juce::FontOptions (11.0f)); g.drawText (juce::String::fromUTF8 ("\xe2\x86\x94 Timing"), (int) x0 - 4, area.getY() + 2, 70, 12, juce::Justification::left);
            }
        }
        if (tool == Tool::Split && hoverPos.x >= 0)
        {
            const int bnd = boundaryAt (an, snap.offsets, hoverPos);
            if (bnd >= 0)
            {
                const auto& A = an.notes[(size_t) bnd]; const auto& B = an.notes[(size_t) bnd + 1];
                const float x0 = xOf (area, (float) warpCache.toDst (A.endSec)), x1 = xOf (area, (float) warpCache.toDst (B.startSec));
                g.setColour (pl::blobOff.withAlpha (0.35f)); g.fillRect (juce::Rectangle<float> (x0 - 4, (float) area.getY(), std::max (8.0f, x1 - x0 + 8), (float) area.getHeight()));
                g.setColour (pl::blobOff); g.setFont (juce::FontOptions (11.0f)); g.drawText ("Gộp", (int) x0 - 4, area.getY() + 2, 40, 12, juce::Justification::left);
            }
            else if (hitNote (an, snap.offsets, hoverPos) >= 0)
            {
                g.setColour (juce::Colours::white);
                for (float y = (float) area.getY(); y < (float) area.getBottom(); y += 8.0f) g.drawVerticalLine (hoverPos.x, y, y + 4.0f);
                g.setFont (juce::FontOptions (11.0f)); g.drawText ("Cắt", hoverPos.x + 4, area.getY() + 2, 40, 12, juce::Justification::left);
            }
        }

        // playhead
        double st = 0;
        if (playheadSourceTime (*mod, st))
        {
            const float x = xOf (area, (float) st);
            g.setColour (pl::playhead); g.drawVerticalLine ((int) x, (float) area.getY(), (float) area.getBottom());
        }
    }

    //========== chuột / phím ==========
    void mouseDown (const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        if (tool == Tool::Hand || e.mods.isMiddleButtonDown())
        {
            panning = true; panLast = e.getPosition();
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
            return;
        }
        auto* mod = currentMod(); if (! mod) return;
        auto snap = takeSnap (*mod); if (! snap.analysis) return;
        const int hit = hitNote (*snap.analysis, snap.offsets, e.getPosition());
        pushed = false;
        if (tool == Tool::Time)
        {
            const int bnd = boundaryAt (*snap.analysis, snap.offsets, e.getPosition());
            if (bnd >= 0) { mode = Mode::Time; timeIdx = bnd; startShift = snap.shifts[(size_t) bnd]; dragStartX = e.x; }
            repaint(); return;
        }
        if (tool == Tool::Split)
        {
            const auto area = rollArea();
            const int bnd = boundaryAt (*snap.analysis, snap.offsets, e.getPosition());
            bool changed = false;
            if (bnd >= 0)
            {
                const auto& A = snap.analysis->notes[(size_t) bnd]; const auto& B = snap.analysis->notes[(size_t) bnd + 1];
                changed = mod->state->mergeAt (0.5 * ((double) A.endSec + (double) B.startSec));
            }
            else if (hit >= 0)
                changed = mod->state->splitAt (warpCache.toSrc ((double) scrollSec + (double) (e.x - area.getX()) / (double) pxPerSec));
            if (changed) { selected.clear(); mod->commitEdit(); }
            repaint(); return;
        }
        if (hit >= 0)
        {
            if (e.mods.isShiftDown()) { if (! selected.erase (hit)) selected.insert (hit); }
            else if (! selected.count (hit)) selected = { hit };
            if (! selected.count (hit)) { repaint(); return; }
            mode = Mode::Move; anchor = hit; dragStartY = e.y;
            startOff = snap.offsets; startVib = snap.vibs; startDrift = snap.drifts; startFormant = snap.formants;
        }
        else
        {
            if (! e.mods.isShiftDown()) selected.clear();
            baseSelection = selected;
            mode = Mode::Marquee; marqueeStart = e.getPosition(); marquee = {};
        }
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (panning)
        {
            const auto p = e.getPosition();
            panBy (p.x - panLast.x, p.y - panLast.y);
            panLast = p;
            return;
        }
        auto* mod = currentMod(); if (! mod) return;
        auto snap = takeSnap (*mod); if (! snap.analysis) return;
        const float rowH = rowPx;

        if (mode == Mode::Marquee)
        {
            marquee = juce::Rectangle<int> (marqueeStart, e.getPosition());
            selected = baseSelection;
            const auto area = rollArea();
            for (size_t i = 0; i < snap.analysis->notes.size(); ++i)
                if (blobRect (snap.analysis->notes[i], snap.offsets[i], area, rowH).toNearestInt().intersects (marquee)) selected.insert ((int) i);
            repaint(); return;
        }
        if (mode == Mode::Time && timeIdx >= 0)
        {
            float lo, hi;
            TimeWarp::shiftRange (snap.analysis->notes, snap.analysis->frames, snap.shifts, (size_t) timeIdx, lo, hi);
            const float ns = juce::jlimit (lo, hi, startShift + (float) (e.x - dragStartX) / pxPerSec);
            if (! pushed) { mod->state->pushUndo(); pushed = true; }
            mod->state->setShift ((size_t) timeIdx, ns);
            repaint(); return;
        }
        if (mode != Mode::Move || selected.empty()) return;
        if (! pushed) { mod->state->pushUndo(); pushed = true; }

        if (tool == Tool::Pitch)
        {
            const float delta = (float) (dragStartY - e.y) / rowH;
            const float med = snap.analysis->notes[(size_t) anchor].medianMidi;
            float d = delta;
            if (! e.mods.isAltDown())   // mặc định: note được kéo vào đúng nốt bán cung
                d = (float) currentScale().snap (med + startOff[(size_t) anchor] + delta) - (med + startOff[(size_t) anchor]);
            for (int i : selected) mod->state->setNote ((size_t) i, startOff[(size_t) i] + d, startVib[(size_t) i], startDrift[(size_t) i], startFormant[(size_t) i]);
        }
        else if (tool == Tool::Vibrato)
        {
            const float d = (float) (dragStartY - e.y) / 90.0f;
            for (int i : selected) mod->state->setNote ((size_t) i, startOff[(size_t) i], juce::jlimit (0.0f, 2.0f, startVib[(size_t) i] + d), startDrift[(size_t) i], startFormant[(size_t) i]);
        }
        else if (tool == Tool::Drift)   // kéo lên = giữ/khuếch đại độ trôi, kéo xuống = làm phẳng
        {
            const float d = (float) (dragStartY - e.y) / 90.0f;
            for (int i : selected) mod->state->setNote ((size_t) i, startOff[(size_t) i], startVib[(size_t) i], juce::jlimit (0.0f, 2.0f, startDrift[(size_t) i] + d), startFormant[(size_t) i]);
        }
        else   // Formant: kéo lên = dịch lên (giọng "sáng/nhỏ" hơn), kéo xuống = dịch xuống; 8 px ≈ 1 nửa cung, tối đa ±12
        {
            const float d = (float) (dragStartY - e.y) / 8.0f;
            for (int i : selected) mod->state->setNote ((size_t) i, startOff[(size_t) i], startVib[(size_t) i], startDrift[(size_t) i], juce::jlimit (-12.0f, 12.0f, startFormant[(size_t) i] + d));
        }
        repaint();
    }

    void mouseMove (const juce::MouseEvent& e) override { hoverPos = e.getPosition(); if (tool == Tool::Split || tool == Tool::Time) repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { hoverPos = { -1, -1 }; if (tool == Tool::Split || tool == Tool::Time) repaint(); }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (panning) { panning = false; updateCursor(); return; }
        if ((mode == Mode::Move || mode == Mode::Time) && pushed) if (auto* mod = currentMod()) mod->commitEdit();
        mode = Mode::None; pushed = false; marquee = {}; repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        auto* mod = currentMod(); if (! mod) return;
        auto snap = takeSnap (*mod); if (! snap.analysis) return;
        if (tool == Tool::Time)
        {
            const int bnd = boundaryAt (*snap.analysis, snap.offsets, e.getPosition());
            if (bnd >= 0 && std::abs (snap.shifts[(size_t) bnd]) > 1e-4f) { mod->state->pushUndo(); mod->state->setShift ((size_t) bnd, 0.0f); mod->commitEdit(); }
            repaint(); return;
        }
        const int i = hitNote (*snap.analysis, snap.offsets, e.getPosition());
        if (i >= 0) { selected = { i }; correct (1.0f, true); }
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const auto area = rollArea();
        const bool ctrl = e.mods.isCtrlDown() || e.mods.isCommandDown();
        if (ctrl && e.mods.isShiftDown())            // Ctrl+Shift+lăn: zoom dọc quanh con trỏ
        {
            const float m = visTop - (float) (e.y - area.getY()) / rowPx;
            rowPx = juce::jlimit (6.0f, 64.0f, rowPx * std::exp (w.deltaY));
            visTop = m + (float) (e.y - area.getY()) / rowPx;
        }
        else if (ctrl)                                // Ctrl+lăn: zoom ngang quanh con trỏ
        {
            const float t = scrollSec + (float) (e.x - area.getX()) / pxPerSec;
            pxPerSec = juce::jlimit (5.0f, 3000.0f, pxPerSec * std::exp (w.deltaY));
            scrollSec = t - (float) (e.x - area.getX()) / pxPerSec;
        }
        else if (e.mods.isShiftDown())                // Shift+lăn: cuộn dọc
            visTop += (w.deltaY != 0 ? w.deltaY : w.deltaX) * 300.0f / rowPx;
        else                                          // lăn: cuộn ngang
            scrollSec -= (w.deltaX != 0 ? w.deltaX : w.deltaY) * 300.0f / pxPerSec;
        clampView();
        repaint();
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        const auto m = k.getModifiers();
        const int c = k.getKeyCode();
        if (c == juce::KeyPress::upKey || c == juce::KeyPress::downKey)
        { moveSelected (c == juce::KeyPress::upKey ? 1 : -1, m.isShiftDown()); return true; }
        if (m.isCommandDown() && (c == 'Z' || c == 'z')) { m.isShiftDown() ? redo() : undo(); return true; }
        if (m.isCommandDown() && (c == 'Y' || c == 'y')) { redo(); return true; }
        if (m.isCommandDown() && (c == 'A' || c == 'a')) { selectAll(); return true; }
        if (c == juce::KeyPress::deleteKey || c == juce::KeyPress::backspaceKey) { resetSelected(); return true; }
        if (c == 'P' || c == 'p') { setTool (Tool::Pitch); return true; }
        if (c == 'V' || c == 'v') { setTool (Tool::Vibrato); return true; }
        if (c == 'D' || c == 'd') { setTool (Tool::Drift); return true; }
        if (c == 'F' || c == 'f') { setTool (Tool::Formant); return true; }
        if (c == 'T' || c == 't') { setTool (Tool::Time); return true; }
        if (c == 'X' || c == 'x') { setTool (Tool::Split); return true; }
        if (c == 'H' || c == 'h') { setTool (Tool::Hand); return true; }
        if (c == 'S' || c == 's') { correctSelected (1.0f); return true; }
        return false;
    }

private:
    enum class Mode { None, Move, Marquee, Time };
    static constexpr int keyW = 48, rulerH = 22;

    juce::Rectangle<int> rollArea() const { return getLocalBounds().reduced (4).withTrimmedLeft (keyW).withTrimmedTop (rulerH); }
    float xOf (juce::Rectangle<int> a, float t) const { return (float) a.getX() + (t - scrollSec) * pxPerSec; }
    static void msg (juce::Graphics& g, const juce::String& s)
    { g.setColour (juce::Colours::grey); g.setFont (juce::FontOptions (15.0f)); g.drawText (s, g.getClipBounds(), juce::Justification::centred); }
    static juce::String noteName (int m)
    { static const char* n[] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" }; return juce::String (n[((m % 12) + 12) % 12]) + juce::String (m / 12 - 1); }
    static juce::String timeLabel (double t, double step)
    {
        const int mins = (int) (t / 60); const double sec = t - mins * 60;
        return juce::String (mins) + ":" + (sec < 10 ? "0" : "") + juce::String (sec, step < 1 ? (step < 0.1 ? 2 : 1) : 0);
    }

    juce::Rectangle<float> blobRect (const Note& n, float off, juce::Rectangle<int> area, float rowH) const
    {
        const int row = (int) std::lround (n.medianMidi + off);
        const float x0 = xOf (area, (float) warpCache.toDst (n.startSec)), x1 = xOf (area, (float) warpCache.toDst (n.endSec));
        juce::ignoreUnused (rowH);
        return juce::Rectangle<float> (x0, rowTopY (row), std::max (4.0f, x1 - x0), rowPx).reduced (0.0f, 1.5f);
    }

    void drawWave (juce::Graphics& g, const AudioData& a, float peak, const Note& n, juce::Rectangle<float> r, juce::Rectangle<int> area)
    {
        const int i0 = std::max (0, (int) (n.startSec * a.sr)), i1 = std::min (a.numSamples(), (int) (n.endSec * a.sr));
        if (i1 - i0 < 64 || r.getWidth() < 10 || a.ch.empty()) return;
        const float x0 = std::max (r.getX(), (float) area.getX()), x1 = std::min (r.getRight(), (float) area.getRight());
        const float cy = r.getCentreY(), half = r.getHeight() * 0.5f - 2.0f;
        if (half < 2.0f || x1 <= x0) return;
        const double spp = (double) (i1 - i0) / (double) r.getWidth();
        const auto& ch = a.ch[0];
        std::vector<float> amp;
        for (float x = x0; x < x1; x += 2.0f)
        {
            const int s0 = i0 + (int) ((double) (x - r.getX()) * spp), s1 = std::min (i1, s0 + std::max (1, (int) (spp * 2)));
            const int stride = std::max (1, (s1 - s0) / 24);
            float m = 0; for (int s = s0; s < s1; s += stride) m = std::max (m, std::abs (ch[(size_t) s]));
            amp.push_back (std::min (1.0f, m / peak) * half);
        }
        juce::Path p; float x = x0;
        p.startNewSubPath (x0, cy);
        for (float v : amp) { p.lineTo (x, cy - v); x += 2.0f; }
        for (size_t k = amp.size(); k-- > 0;) { x -= 2.0f; p.lineTo (x, cy + amp[k]); }
        p.closeSubPath();
        g.setColour (juce::Colours::white.withAlpha (0.28f)); g.fillPath (p);
    }

    void timerCallback() override
    {
        bool need = false;
        if (auto* m = currentMod())
        {
            const int rev = m->state->uiRevision.load();
            if (rev != seenRevision || m != lastMod) { seenRevision = rev; need = true; }
            const bool rr = m->state->renderRunning.load();
            if (rr != lastRendering) { lastRendering = rr; need = true; }
            if (playheadInfo)
            {
                const double t = playheadInfo->timeSec.load();
                if (t != lastPlayhead) { lastPlayhead = t; need = true; }
            }
        }
        if (need) repaint();
    }

    bool playheadSourceTime (MeluadyneAudioModification& m, double& out) const
    {
        if (! playheadInfo) return false;
        const double song = playheadInfo->timeSec.load();
        for (auto* r : m.getPlaybackRegions())
        {
            const double s = r->getStartInPlaybackTime(), d = r->getDurationInPlaybackTime();
            if (song >= s && song < s + d) { out = r->getStartInAudioModificationTime() + (song - s); return true; }
        }
        return false;
    }

    void onNewSelection (const juce::ARAViewSelection& sel) override
    {
        for (auto* r : sel.getPlaybackRegions<juce::ARAPlaybackRegion>())
            if (auto* m = r->getAudioModification<MeluadyneAudioModification>()) { selectedMod = m; selected.clear(); break; }
        repaint();
    }

    MeluadyneAudioModification* currentMod()
    {
        auto* dc = view.getDocumentController();
        if (dc == nullptr || dc->getDocument() == nullptr) return nullptr;
        MeluadyneAudioModification* first = nullptr;
        for (auto* s : dc->getDocument()->getAudioSources())
            for (auto* m : s->getAudioModifications<MeluadyneAudioModification>())
            {
                if (m == selectedMod) { lastMod = m; return m; }
                if (! first) first = m;
            }
        if (selectedMod != first) { selectedMod = first; selected.clear(); }
        lastMod = first;
        return first;
    }

    // Trả về i nếu con trỏ nằm ở ranh giới giữa note i và i+1 (hai note liền nhau), ngược lại -1
    EditState::Snapshot takeSnap (MeluadyneAudioModification& m)
    {
        auto sn = m.state->snapshot();
        warpCache = sn.analysis ? TimeWarp::build (sn.analysis->notes, sn.analysis->frames, sn.shifts) : TimeWarp();
        return sn;
    }

    int boundaryAt (const Analysis& an, const std::vector<float>& offs, juce::Point<int> p) const
    {
        const auto area = rollArea();
        const float rowH = rowPx;
        for (size_t i = 0; i + 1 < an.notes.size(); ++i)
        {
            if (! NoteSegmenter::contiguous (an.frames, an.notes[i], an.notes[i + 1])) continue;
            const float x0 = xOf (area, (float) warpCache.toDst (an.notes[i].endSec)) - 5.0f, x1 = xOf (area, (float) warpCache.toDst (an.notes[i + 1].startSec)) + 5.0f;
            if ((float) p.x < x0 || (float) p.x > x1) continue;
            const auto ra = blobRect (an.notes[i], offs[i], area, rowH), rb = blobRect (an.notes[i + 1], offs[i + 1], area, rowH);
            const float top = std::min (ra.getY(), rb.getY()) - rowH, bot = std::max (ra.getBottom(), rb.getBottom()) + rowH;
            if ((float) p.y >= top && (float) p.y <= bot) return (int) i;
        }
        return -1;
    }

    int hitNote (const Analysis& an, const std::vector<float>& offs, juce::Point<int> p) const
    {
        const auto area = rollArea();
        const float rowH = rowPx;
        for (size_t i = an.notes.size(); i-- > 0;)
            if (blobRect (an.notes[i], offs[i], area, rowH).expanded (0, 1).contains (p.toFloat())) return (int) i;
        return -1;
    }

    // Khi có kết quả phân tích mới: vừa khít khung nhìn. Sau đó người dùng tự cuộn/zoom.
    void syncRange (const Analysis& an, const std::vector<float>&, juce::Rectangle<int> area)
    {
        if (an.id == lastAnalysisId) return;
        lastAnalysisId = an.id;
        float mn = 1000, mx = 0;
        for (auto& n : an.notes) { mn = std::min (mn, n.medianMidi); mx = std::max (mx, n.medianMidi); }
        int lo = (int) std::floor (mn) - 6, hi = (int) std::ceil (mx) + 6;
        if (hi - lo < 24) { const int c = (hi + lo) / 2; lo = c - 12; hi = c + 12; }
        rowPx = juce::jlimit (6.0f, 64.0f, (float) area.getHeight() / (float) (hi - lo + 1));
        visTop = (float) hi + 0.5f;
        const float dur = an.frames.empty() ? 1.0f : an.frames.back().timeSec;
        pxPerSec = std::max (5.0f, (float) area.getWidth() / std::max (0.5f, dur)); scrollSec = 0;
        selected.clear();
    }

    float rowTopY (int m) const { return (float) rollArea().getY() + (visTop - ((float) m + 0.5f)) * rowPx; }

    void clampView()
    {
        scrollSec = std::max (-0.5f, scrollSec);
        visTop = juce::jlimit (14.0f, 134.0f, visTop);
    }
    void panBy (int dx, int dy) { scrollSec -= (float) dx / pxPerSec; visTop += (float) dy / rowPx; clampView(); repaint(); }
    void updateCursor() { setMouseCursor (tool == Tool::Hand ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); }

    // Mũi tên lên/xuống: dời các note đã chọn một nốt trong thang (hoặc một nửa cung); Shift = một quãng tám
    void moveSelected (int dir, bool octave)
    {
        auto* m = currentMod(); if (! m || selected.empty()) return;
        auto s = m->state->snapshot(); if (! s.analysis) return;
        const Scale sc = currentScale();
        m->state->pushUndo();
        for (int i : selected)
        {
            if (i < 0 || i >= (int) s.offsets.size()) continue;
            const float med = s.analysis->notes[(size_t) i].medianMidi;
            const int cur = (int) std::lround (med + s.offsets[(size_t) i]);
            const int target = octave ? cur + 12 * dir : sc.step (cur, dir);
            m->state->setNote ((size_t) i, (float) target - med, s.vibs[(size_t) i], s.drifts[(size_t) i], s.formants[(size_t) i]);
        }
        m->commitEdit();
        repaint();
    }

    void selectAll()
    {
        auto* m = currentMod(); if (! m) return;
        auto s = m->state->snapshot(); if (! s.analysis) return;
        selected.clear(); for (size_t i = 0; i < s.analysis->notes.size(); ++i) selected.insert ((int) i);
        repaint();
    }

    // strength 0..1: kéo cao độ trung tâm về nốt bán cung gần nhất
    void correct (float strength, bool onlySelected)
    {
        auto* m = currentMod(); if (! m) return;
        auto s = m->state->snapshot(); if (! s.analysis) return;
        if (onlySelected && selected.empty()) return;
        bool pushedHere = false, changed = false;
        for (size_t i = 0; i < s.analysis->notes.size(); ++i)
        {
            if (onlySelected && ! selected.count ((int) i)) continue;
            const float med = s.analysis->notes[i].medianMidi;
            const float off = strength * ((float) currentScale().snap (med) - med);
            if (std::abs (off - s.offsets[i]) < 1e-4f) continue;
            if (! pushedHere) { m->state->pushUndo(); pushedHere = true; }
            m->state->setNote (i, off, s.vibs[i], s.drifts[i], s.formants[i]); changed = true;
        }
        if (changed) m->commitEdit();
        repaint();
    }

    void resetNotes (bool onlySelected)
    {
        auto* m = currentMod(); if (! m) return;
        auto s = m->state->snapshot(); if (! s.analysis) return;
        if (onlySelected && selected.empty()) return;
        bool pushedHere = false, changed = false;
        for (size_t i = 0; i < s.analysis->notes.size(); ++i)
        {
            if (onlySelected && ! selected.count ((int) i)) continue;
            if (std::abs (s.offsets[i]) < 1e-4f && std::abs (s.vibs[i] - 1.0f) < 1e-4f && std::abs (s.drifts[i] - 1.0f) < 1e-4f && std::abs (s.formants[i]) < 1e-4f && std::abs (s.shifts[i]) < 1e-4f) continue;
            if (! pushedHere) { m->state->pushUndo(); pushedHere = true; }
            m->state->setNote (i, 0.0f, 1.0f, 1.0f, 0.0f); m->state->setShift (i, 0.0f); changed = true;
        }
        if (changed) m->commitEdit();
        repaint();
    }

    juce::ARAEditorView& view;
    PlayheadInfo* playheadInfo;
    ScaleSettings* scaleSettings;
    Scale currentScale() const { return scaleSettings ? scaleSettings->get() : Scale(); }
    MeluadyneAudioModification* selectedMod = nullptr;
    MeluadyneAudioModification* lastMod = nullptr;
    int lastAnalysisId = -1;
    juce::Point<int> hoverPos { -1, -1 };
    std::set<int> selected, baseSelection;
    std::vector<float> startOff, startVib, startDrift, startFormant;
    Tool tool = Tool::Pitch;
    Mode mode = Mode::None;
    juce::Point<int> marqueeStart; juce::Rectangle<int> marquee;
    TimeWarp warpCache;
    int timeIdx = -1, dragStartX = 0; float startShift = 0;
    int seenRevision = -1, dragStartY = 0, anchor = -1;
    float visTop = 72.5f, rowPx = 14.0f;      // nốt MIDI ở mép trên khung nhìn và số pixel mỗi bán cung
    bool panning = false; juce::Point<int> panLast;
    bool pushed = false, lastRendering = false;
    float pxPerSec = 100.0f, scrollSec = 0;
    double lastPlayhead = -1;
};
