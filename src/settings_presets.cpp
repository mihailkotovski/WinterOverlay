#include "settings_window.h"
#include "resource.h"

#include <algorithm>

namespace {
INT_PTR CALLBACK PresetNameDialog(HWND dialog, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_INITDIALOG) {
        SetWindowLongPtrW(dialog, DWLP_USER, lParam);
        SendDlgItemMessageW(dialog, IDC_PRESET_NAME, EM_SETLIMITTEXT, 64, 0);
        EnableWindow(GetDlgItem(dialog, IDOK), FALSE);
        return TRUE;
    }
    if (msg != WM_COMMAND) return FALSE;
    if (LOWORD(wParam) == IDCANCEL) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    if (LOWORD(wParam) == IDOK || (LOWORD(wParam) == IDC_PRESET_NAME && HIWORD(wParam) == EN_CHANGE)) {
        wchar_t text[65]{};
        GetDlgItemTextW(dialog, IDC_PRESET_NAME, text, 65);
        std::wstring name(text);
        const auto first = name.find_first_not_of(L" \t\r\n");
        EnableWindow(GetDlgItem(dialog, IDOK), first != std::wstring::npos);
        if (LOWORD(wParam) == IDOK && first != std::wstring::npos) {
            auto* result = reinterpret_cast<std::wstring*>(GetWindowLongPtrW(dialog, DWLP_USER));
            *result = name.substr(first, name.find_last_not_of(L" \t\r\n") - first + 1);
            EndDialog(dialog, IDOK);
        }
        return TRUE;
    }
    return FALSE;
}
}

void SettingsWindow::EditPresets(int removeIndex) {
    auto next = m_presets;
    auto confirm = [&](const std::wstring& question) {
        return MessageBoxW(m_hwnd, question.c_str(), L"WinterOverlay", MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES;
    };
    if (removeIndex >= 0) {
        if (static_cast<size_t>(removeIndex) >= next.size() ||
            !confirm(L"Удалить пресет «" + next[removeIndex].name + L"»?")) return;
        next.erase(next.begin() + removeIndex);
    } else {
        std::wstring name;
        const auto result = DialogBoxParamW(m_hInstance, MAKEINTRESOURCEW(IDD_SAVE_PRESET), m_hwnd,
                                            PresetNameDialog, reinterpret_cast<LPARAM>(&name));
        if (result != IDOK) return;
        auto match = std::find_if(next.begin(), next.end(), [&](const EffectPreset& preset) {
            return CompareStringOrdinal(name.c_str(), -1, preset.name.c_str(), -1, TRUE) == CSTR_EQUAL;
        });
        if (match == next.end()) {
            next.insert(next.begin(), EffectPreset{name, *m_config});
        } else {
            if (!confirm(L"Заменить пресет «" + match->name + L"» текущими настройками?")) return;
            match->settings = *m_config;
        }
    }
    if (!ConfigManager::SavePresets(next)) {
        MessageBoxW(m_hwnd, L"Не удалось сохранить пресеты. Проверьте доступ к файлу presets.ini.",
                    L"WinterOverlay", MB_OK | MB_ICONERROR);
        return;
    }
    m_presets = std::move(next);
    m_hoverId = 0;
    if (m_focusId) m_focusId = CID_PRESET_SAVE;
    if (removeIndex < 0) TriggerFeedback(CID_PRESET_SAVE, 0, 0.5f, 0.5f);
    m_dirty = true;
}

float SettingsWindow::DrawPresetsPage(ID2D1DeviceContext* ctx, float x, float y, float w,
                                      float time, std::vector<HitRegion>& hits) {
    auto text = [&](const std::wstring& label, IDWriteTextFormat* font, D2D1_RECT_F r, D2D1_COLOR_F color) {
        m_brush->SetColor(color);
        ctx->DrawTextW(label.c_str(), static_cast<UINT32>(label.size()), font, r, m_brush.Get());
    };
    text(L"Пресеты", m_tfPageTitle.Get(), {x,y,x+w,y+32}, m_theme.textPrimary);
    y += 38;
    text(m_config->paused ? L"Показ на паузе. Изменения будут видны после возобновления." :
         L"Выбор сразу меняет эффекты, непрозрачность и частоту кадров.",
         m_tfCardDesc.Get(), {x,y,x+w,y+18}, m_theme.textSecondary);
    y += 30;
    DrawLandscape(ctx, {x,y,x+w,y+136}, time, hits);
    y += 152;
    DrawSectionHeader(ctx, x, y, w, L"Готовые пресеты");
    y += 26;
    const auto& builtin = ConfigManager::BuiltInPresets();
    const wchar_t* descriptions[] = {L"Огоньки, снег и фейерверки", L"Тёплый свет и лёгкий снег",
                                     L"Густой снег, ветер и иней", L"Лёгкие точки · 45% · 30 FPS"};
    const int icons[] = {ICON_Garland, ICON_Brightness, ICON_Wind, ICON_WindowSnow};
    const float cardW = (w-8)/2;
    for (int i = 0; i < static_cast<int>(builtin.size()); ++i) {
        const float left = x + (i%2)*(cardW+8), top = y + (i/2)*74.0f;
        const auto r = D2D1::RectF(left,top,left+cardW,top+66);
        const auto id = CID_BUILTIN + i;
        const bool current = builtin[i].settings == *m_config;
        DrawCardBackground(ctx,r,8,GetHoverAnim(id),GetPressAnim(id), current ? 1.f : 0.f);
        DrawVectorIcon(ctx, icons[i], left+24, top+33, 19, current ? m_theme.accent : m_theme.textSecondary);
        text(builtin[i].name,m_tfCardTitle.Get(),{left+44,top+11,r.right-31,top+32},m_theme.textPrimary);
        text(descriptions[i],m_tfCardDesc.Get(),{left+44,top+32,r.right-7,top+55},m_theme.textSecondary);
        if (current) DrawAnimatedCheckmark(ctx,r.right-18,top+22,11,1,1.8f,m_theme.accent);
        hits.push_back({id, HitKind::ApplyPreset, r, true, i, 0, descriptions[i]});
    }
    y += 158;
    DrawSectionHeader(ctx, x, y+6, w, L"Мои пресеты");
    const auto save = D2D1::RectF(x+w-180,y,x+w,y+34);
    DrawFluentButton(ctx,CID_PRESET_SAVE,save,ICON_None,L"Сохранить текущий",false);
    hits.push_back({CID_PRESET_SAVE,HitKind::SavePreset,save,true,0,0,L"Сохранить настройки под своим именем"});
    y += 46;
    if (m_presets.empty()) {
        text(L"Здесь появятся сохранённые наборы эффектов.",m_tfCardDesc.Get(),{x+2,y,x+w,y+24},m_theme.textSecondary);
        return y+24;
    }
    for (int i = 0; i < static_cast<int>(m_presets.size()); ++i) {
        const auto& preset = m_presets[i];
        const auto& effects = preset.settings;
        const auto id = CID_CUSTOM + i*2;
        const auto r = D2D1::RectF(x,y,x+w-108,y+58);
        const auto remove = D2D1::RectF(r.right+10,y+12,x+w,y+46);
        if (r.bottom >= m_contentClipRect.top && y <= m_contentClipRect.bottom) {
            const bool current = effects == *m_config;
            DrawCardBackground(ctx,r,8,GetHoverAnim(id),GetPressAnim(id),current ? 1.f : 0.f);
            text(preset.name,m_tfCardTitle.Get(),{x+14,y+8,r.right-36,y+29},m_theme.textPrimary);
            const auto fps = effects.fpsLimit == FpsLimit::VSync ? L"VSync" :
                             effects.fpsLimit == FpsLimit::Fps30 ? L"30 FPS" : L"60 FPS";
            const auto summary = std::to_wstring(effects.EffectCount()) + L" из 6 эффектов · " +
                std::to_wstring(static_cast<int>(effects.opacity*100+0.5f)) + L"% · " + fps;
            text(summary,m_tfCardDesc.Get(),{x+14,y+29,r.right-36,y+49},m_theme.textSecondary);
            if (current) DrawAnimatedCheckmark(ctx,r.right-20,y+29,11,1,1.8f,m_theme.accent);
            DrawFluentButton(ctx,id+1,remove,ICON_None,L"Удалить",false);
        }
        hits.push_back({id,HitKind::ApplyPreset,r,true,i,1,preset.name});
        hits.push_back({id+1,HitKind::DeletePreset,remove,true,i,1,L"Удалить пресет «"+preset.name+L"»"});
        y += 66;
    }
    return y;
}
