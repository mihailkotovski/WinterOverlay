#include "settings_window.h"

#include <algorithm>
#include <cmath>

void SettingsWindow::ChangePage(SettingsPage page) {
    if (page == m_page || page == SettingsPage::Count) return;
    m_page = page;
    m_pageTransition = 0;
    m_scrollY = m_scrollTargetY = 0;
    m_hoverTime = 0;
    m_hoverId = 0;
    if (m_focusId) m_focusId = CID_NAV_BASE + static_cast<uint32_t>(page);
    m_hits.clear();
    m_dirty = true;
}

void SettingsWindow::HandleKey(WPARAM key, bool repeat) {
    if (key == VK_ESCAPE) {
        Hide();
        return;
    }
    if (!m_config || m_pressId || m_activeResizeEdge) return;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const int pageCount = static_cast<int>(SettingsPage::Count);
    const bool previous = key == VK_LEFT || key == VK_UP || (key == VK_TAB && shift);
    const bool arrow = key == VK_LEFT || key == VK_RIGHT || key == VK_UP || key == VK_DOWN;
    const int step = previous ? -1 : 1;
    if (ctrl && (key == VK_TAB || (key >= '1' && key < '1' + static_cast<WPARAM>(pageCount)))) {
        const int page = key == VK_TAB ? (static_cast<int>(m_page) + step + pageCount) % pageCount :
                                         static_cast<int>(key - '1');
        m_focusId = CID_NAV_BASE + page;
        ChangePage(static_cast<SettingsPage>(page));
        m_dirty = true;
        return;
    }
    if (ctrl && key == 'Z' && m_beforeReset && !repeat) {
        UndoReset();
        return;
    }
    std::vector<const HitRegion*> order;
    for (const auto& hit : m_hits) {
        if (hit.enabled && (hit.kind == HitKind::Sidebar || hit.kind == HitKind::NavTab || hit.inScrollArea))
            order.push_back(&hit);
    }
    for (const auto& hit : m_hits)
        if (hit.kind == HitKind::FooterHide || hit.kind == HitKind::FooterExit) order.push_back(&hit);
    if (order.empty()) return;
    const auto current = std::find_if(order.begin(), order.end(), [&](const auto* h) { return h->id == m_focusId; });
    const auto* focus = current == order.end() ? nullptr : *current;
    auto activate = [&](const HitRegion& hit) {
        const auto r = hit.rect;
        ActivateHit(hit, (r.left+r.right)/2, (r.top+r.bottom)/2);
    };
    if ((key == VK_RETURN || key == VK_SPACE) && focus && !repeat) {
        activate(*focus);
        return;
    }
    if (focus && focus->kind == HitKind::SliderTrack && (arrow || key == VK_HOME || key == VK_END)) {
        const int delta = (key == VK_UP || key == VK_RIGHT ? 1 : -1) * (shift ? 10 : 1);
        const int percent = static_cast<int>(std::round(m_config->opacity * 100));
        const int next = key == VK_HOME ? 25 : key == VK_END ? 100 : std::clamp(percent + delta, 25, 100);
        if (next != percent) {
            m_config->opacity = next / 100.0f;
            CommitConfig();
        }
        return;
    }
    if (key == VK_PRIOR || key == VK_NEXT || key == VK_HOME || key == VK_END) {
        if (key == VK_HOME) m_scrollTargetY = 0;
        else if (key == VK_END) m_scrollTargetY = m_contentHeight;
        else m_scrollTargetY += (key == VK_PRIOR ? -1 : 1) * (m_viewportHeight - 40);
        ClampScroll(false);
        m_focusId = m_hoverId = 0;
        m_dirty = true;
        return;
    }
    if (!arrow && key != VK_TAB) return;
    const int count = static_cast<int>(order.size());
    int index = focus ? static_cast<int>(current-order.begin()) : (previous ? count : -1);
    m_hoverId = 0;
    m_dirty = true;
    if (arrow && focus && focus->kind == HitKind::NavTab) {
        ChangePage(static_cast<SettingsPage>((focus->paramA + step + pageCount) % pageCount));
        return;
    }
    if (arrow && focus && (focus->kind == HitKind::SegmentedOption || focus->kind == HitKind::PaletteCard ||
        focus->kind == HitKind::SnowShapeCard || focus->kind == HitKind::SnowStyleCard ||
        focus->kind == HitKind::ClickStyleCard)) {
        int first = index, last = index;
        while (first > 0 && order[first-1]->kind == focus->kind) --first;
        while (last+1 < count && order[last+1]->kind == focus->kind) ++last;
        index += step;
        if (index > last) index = first;
        if (index < first) index = last;
        m_focusId = order[index]->id;
        activate(*order[index]);
        return;
    }
    int distance = 1;
    if (focus && (key == VK_DOWN || key == VK_UP) &&
        ((focus->id >= CID_OV_SNOW && focus->id <= CID_OV_CLICK) ||
         (focus->kind == HitKind::ApplyPreset && !focus->paramB))) distance = 2;
    m_focusId = order[(index + step * distance + count) % count]->id;
}

void SettingsWindow::DrawFocusAndHint(ID2D1DeviceContext* ctx, float width, float height) {
    const HitRegion* focus = nullptr;
    const HitRegion* hovered = nullptr;
    for (const auto& hit : m_hits) {
        if (hit.id == m_focusId && hit.enabled) focus = &hit;
        if (hit.id == m_hoverId && hit.enabled) hovered = &hit;
    }
    if (!focus && m_focusId) m_focusId = 0;
    if (focus && m_isActive) {
        auto r = focus->rect;
        if (focus->inScrollArea) {
            if (r.top < m_contentClipRect.top+6)
                m_scrollTargetY = m_scrollY + r.top-m_contentClipRect.top-9;
            else if (r.bottom > m_contentClipRect.bottom-6)
                m_scrollTargetY = m_scrollY + r.bottom-m_contentClipRect.bottom+9;
            ClampScroll(false);
            ctx->PushAxisAlignedClip(m_contentClipRect,D2D1_ANTIALIAS_MODE_ALIASED);
        }
        const auto ring = D2D1::RoundedRect({r.left-2,r.top-2,r.right+2,r.bottom+2},8,8);
        m_brush->SetColor(m_theme.textPrimary);
        ctx->DrawRoundedRectangle(ring,m_brush.Get(),1.6f);
        if (focus->inScrollArea) ctx->PopAxisAlignedClip();
    }
    if (!hovered || hovered->hint.empty() || m_pressId || m_hoverTime < 0.55f || !m_isActive) return;
    const auto r = hovered->rect;
    const auto& hint = hovered->hint;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    const float maxW = std::min(width-40, 510.f);
    if (FAILED(m_dwriteFactory->CreateTextLayout(hint.c_str(), static_cast<UINT32>(hint.size()),
                                                m_tfCardDesc.Get(), maxW, 30, &layout))) return;
    DWRITE_TEXT_METRICS metrics{};
    layout->GetMetrics(&metrics);
    const float w = std::min(maxW, std::ceil(metrics.width)) + 22;
    const float x = std::clamp((r.left+r.right-w)/2, 8.f, width-w-8);
    const float y = std::clamp(r.bottom + 42 < height ? r.bottom+6 : r.top-36, 6.f, height-36);
    const auto tip = D2D1::RoundedRect({x,y,x+w,y+30},6,6);
    m_brush->SetColor(D2D1::ColorF(m_theme.dark ? 0x373B41 : 0xFFFFFF));
    ctx->FillRoundedRectangle(tip,m_brush.Get());
    m_brush->SetColor(m_theme.controlStrongBorder);
    ctx->DrawRoundedRectangle(tip,m_brush.Get(),0.65f);
    m_brush->SetColor(m_theme.textPrimary);
    ctx->DrawTextLayout({x+11,y}, layout.Get(),m_brush.Get());
}
