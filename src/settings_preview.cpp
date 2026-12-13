#include "settings_window.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

using Microsoft::WRL::ComPtr;
using namespace D2D1;

namespace {
constexpr float pi = 3.14159265f;

struct Painter {
    ID2D1DeviceContext* ctx;
    ID2D1SolidColorBrush* brush;

    void Dot(float x, float y, float radius, D2D1_COLOR_F color) const {
        brush->SetColor(color);
        ctx->FillEllipse(Ellipse({x,y}, radius, radius), brush);
    }

    void Line(float x, float y, float u, float v, float width, D2D1_COLOR_F color) const {
        brush->SetColor(color);
        ctx->DrawLine({x,y}, {u,v}, brush, width);
    }

    void Glow(float x, float y, float radius, D2D1_COLOR_F color) const {
        const float strength = color.a;
        for (int i = 6; i > 0; --i) {
            color.a = strength * (7 - i) / 18;
            Dot(x, y, radius * i / 6, color);
        }
    }
};
}

void SettingsWindow::PreviewAction(TrayAction action) {
    if (action == TrayAction::ClearAllSnow) m_snowClearedAt = m_lastTime;
    if (action == TrayAction::DropAllIcicles) m_iceDroppedAt = m_lastTime;
    if (action == TrayAction::RegrowAllIcicles) m_iceDroppedAt = -30;
    m_dirty = true;
}

// Draw the stationary scenery once per size and DPI. Only the overlay changes every frame.
void SettingsWindow::CacheLandscape(float w, float h) {
    if (m_landscape && m_landscapeSize.width == w && m_landscapeSize.height == h &&
        m_landscapeDpi == m_dpiScale) return;
    m_landscape.Reset();
    m_previewClip.Reset();
    m_landscapeSize = {w,h};
    m_landscapeDpi = m_dpiScale;
    m_d2dFactory->CreateRoundedRectangleGeometry(RoundedRect({0,0,w,h}, 9, 9), &m_previewClip);
    ComPtr<ID2D1DeviceContext> ctx;
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(m_d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &ctx)) ||
        FAILED(ctx->CreateSolidColorBrush(ColorF(0u), &brush))) return;
    const auto size = SizeU(static_cast<UINT>(std::ceil(w*m_dpiScale)), static_cast<UINT>(std::ceil(h*m_dpiScale)));
    const auto props = BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET,
        PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96*m_dpiScale, 96*m_dpiScale);
    if (FAILED(ctx->CreateBitmap(size, nullptr, 0, props, &m_landscape))) return;
    ctx->SetTarget(m_landscape.Get());
    ctx->SetDpi(props.dpiX, props.dpiY);
    ctx->BeginDraw();
    ctx->Clear(ColorF(0x1C3452));
    const Painter p{ctx.Get(), brush.Get()};
    const D2D1_GRADIENT_STOP stops[] = {{0,ColorF(0x10203B)}, {0.35f,ColorF(0x3E6592)},
        {0.64f,ColorF(0xE4AEB2)}, {1,ColorF(0x7094BE)}};
    ComPtr<ID2D1GradientStopCollection> colors;
    ComPtr<ID2D1LinearGradientBrush> sky;
    if (SUCCEEDED(ctx->CreateGradientStopCollection(stops, 4, &colors)) &&
        SUCCEEDED(ctx->CreateLinearGradientBrush(LinearGradientBrushProperties({0,0},{0,h}),colors.Get(), &sky)))
        ctx->FillRectangle({0,0,w,h}, sky.Get());

    uint32_t seed = 127;
    auto random = [&] {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(seed >> 8) / 16777216.0f;
    };
    auto polygon = [&](std::initializer_list<D2D1_POINT_2F> points, uint32_t color) {
        ComPtr<ID2D1PathGeometry> path;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(m_d2dFactory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;
        sink->BeginFigure(*points.begin(), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLines(points.begin()+1, static_cast<UINT32>(points.size()-1));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (FAILED(sink->Close())) return;
        brush->SetColor(ColorF(color));
        ctx->FillGeometry(path.Get(), brush.Get());
    };
    for (int i = 0; i < 145; ++i) {
        const float x = w*random(), y = 70*random();
        p.Dot(x, y, 0.25f + random()*0.55f, ColorF(0xFFFFFF, 0.72f));
    }
    p.Glow(w*0.32f, 46, 38, ColorF(0xFFEEBD,0.22f));
    p.Dot(w*0.32f, 46, 10, ColorF(0xFFF7DC));
    for (int j = 0; j < 2; ++j) {
        const auto color = ColorF(j ? 0x2F496B : 0x526E92);
        for (float x = 0; x <= w; x += 2) {
            const float top = 69 + j*14 + 10*std::sin(x*0.026f+2*j) + 5*std::sin(x*0.05f+j) + random()*3;
            p.Line(x,top,x,h,3.0f,color);
        }
    }
    auto pine = [&](float x, float ground, float height, uint32_t color) {
        const float top = ground - height;
        p.Line(x,top,x,ground,height*0.025f,ColorF(color));
        for (int j = 0; j < 7; ++j) {
            const float y = top + height*0.126f*j, b = height*(0.058f + 0.026f*j);
            polygon({{x,y}, {x-b*0.6f,y+height*0.14f}, {x-b*0.45f,y+height*0.13f},
                     {x-b,y+height*0.22f}, {x,y+height*0.19f}, {x+b,y+height*0.22f},
                     {x+b*0.45f,y+height*0.13f}, {x+b*0.6f,y+height*0.14f}}, color);
        }
    };
    for (float x = 0; x < w; x += 3+random()*4) pine(x,106,13+random()*29,0x203958);
    polygon({{0,104},{w*0.18f,96},{w*0.58f,113},{w*0.8f,95},{w,91},{w,h},{0,h}},0x86A6C8);
    polygon({{0,106},{w*0.35f,116},{w*0.77f,97},{w,110},{w,h},{0,h}},0xC0D6F1);
    const float cx = w*0.68f;
    for (int i = 0; i < 38; ++i) {
        const float x = w*random();
        if (std::abs(x-cx) > 51) pine(x,105,14+random()*45,0x172D49);
    }
    auto box = [&](float x, float y, float width, float height, uint32_t color) {
        brush->SetColor(ColorF(color));
        ctx->FillRectangle({cx+x,y,cx+x+width,y+height}, brush.Get());
    };
    box(-30,82,61,23,0x382B38);
    box(15,60,6,20,0x312936);
    polygon({{cx-34,85},{cx-16,65},{cx+18,65},{cx+35,85}},0x19283C);
    polygon({{cx-31,84},{cx-16,67},{cx+1,84},{cx+1,105},{cx-31,105}},0x70483F);
    for (float x : {-23.f,-11.f,9.f,22.f}) {
        p.Glow(cx+x,95,16,ColorF(0xFF933C,0.48f));
        box(x-3,89,6,10,0xFFEAB6);
        box(x,89,1,10,0x985424);
        box(x-3,93,6,1,0x985424);
    }
    polygon({{0,105},{w*0.23f,122},{w*0.57f,115},{w*0.86f,102},{w,109},{w,h},{0,h}},0x7396C2);
    polygon({{0,112},{w*0.16f,115},{w*0.48f,132},{w*0.8f,117},{w,113},{w,h},{0,h}},0x35557D);
    for (int j = 0; j < 14; ++j) {
        const float x = random()*w*0.23f;
        pine(x,140,38+random()*79,0x0E2039);
        pine(w-x*0.78f,140,30+random()*80,0x0E2039);
    }
    if (FAILED(ctx->EndDraw())) m_landscape.Reset();
}

void SettingsWindow::DrawLandscape(ID2D1DeviceContext* ctx, D2D1_RECT_F bounds, float time, std::vector<HitRegion>& hits) {
    if (bounds.bottom < m_contentClipRect.top || bounds.top > m_contentClipRect.bottom) {
        if (m_config->showClickEffects && !m_config->paused)
            hits.push_back({CID_PREVIEW, HitKind::Preview, bounds, true});
        return;
    }
    const auto& c = *m_config;
    const float w = bounds.right - bounds.left, h = bounds.bottom - bounds.top;
    CacheLandscape(w,h);
    D2D1_MATRIX_3X2_F saved;
    ctx->GetTransform(&saved);
    ctx->SetTransform(Matrix3x2F::Translation(bounds.left,bounds.top) * saved);
    const auto local = RectF(0,0,w,h);
    ctx->PushLayer(LayerParameters(local, m_previewClip.Get()), nullptr);
    if (m_landscape) ctx->DrawBitmap(m_landscape.Get(),local);
    const Painter p{ctx,m_brush.Get()};
    const float cx = w*0.68f;
    const auto progress = [](float value) { return std::clamp(value,0.0f,1.0f); };
    if (!c.paused) {
        if (c.opacity < 1) ctx->PushLayer(LayerParameters(local, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                          Matrix3x2F::Identity(), c.opacity), nullptr);
        const float cap = progress((time-m_snowClearedAt-1)/4);
        if (c.HasSnowCaps() && cap > 0) {
            const auto snow = ColorF(0xE8F7FF, cap);
            if (c.showWindowSnow) {
                p.Line(cx-35,85,cx-16,65,4,snow);
                for (int j = 0; j <= 19; ++j) {
                    const float x = cx-16+j;
                    p.Line(x,65.f+j,x+34,65.f+j,1.9f,ColorF(j < 3 ? 0xF5FCFF : 0xBBD8F2,cap));
                }
                for (float x = 0; x < w; x += 2)
                    p.Line(x,h-3-1.6f*std::cos(x*0.072f),x,h,3,snow);
            }
            if (c.showUiElementSnow)
                for (float x : {-23.f,-11.f,9.f,22.f}) p.Line(cx+x-4,89,cx+x+4,89,2,snow);
        }
        const float growth = progress((time-m_iceDroppedAt-5)/10);
        if (c.showIcicles && growth > 0) {
            auto icicle = [&](float x,float y,float len,float size) {
                for (int j = 1; j <= 5; ++j) {
                    const float q = j*0.2f;
                    p.Line(x,y,x,y+growth*len*q,size*(1.15f-q),ColorF(0xA6D8F7,0.37f));
                }
                p.Line(x-size*0.34f,y,x,y+growth*len,0.8f,ColorF(0xE2FAFF,0.94f));
            };
            for (float x = 2; x < w; x += 9) icicle(x,0,10+7*std::sin(x*1.72f),4+2*std::sin(x));
            if (c.showWindowSnow && c.showWindowIcicles && cap > 0)
                for (float x = 5; x < 34; x += 5) icicle(cx+x,85,(5+3*std::sin(x))*cap,2);
        }
        if (c.showGarland) {
            const float span = w/std::round(w/200);
            auto wire = [&](float x) { return 3+18*std::abs(std::sin(pi*x/span)); };
            for (float x = 0; x < w; x += 3) p.Line(x,wire(x),x+3,wire(x+3),1.6f,ColorF(0x112136));
            const int bulbs = static_cast<int>(w/24);
            for (int i = 0; i < bulbs; ++i) {
                const float x = (i+0.5f)*w/bulbs, y = wire(x)+6;
                auto color = GetGarlandSwatchColor(c.garlandPalette,i);
                const float br = ComputeBulbBrightness(c.garlandMode,i,bulbs,time);
                p.Line(x,y-6,x,y-1,2.4f,ColorF(0x12202C));
                color.a = br*0.75f;
                p.Glow(x,y,16,color);
                color.a = br;
                p.Dot(x,y,3,color);
                p.Dot(x-0.7f,y-0.7f,1.3f,ColorF(0xFFFFFF,br));
            }
        }
        if (c.showCornerFrost) {
            for (float sx : {-1.f,1.f}) for (float sy : {-1.f,1.f}) {
                const float x = sx > 0 ? 0 : w, y = sy > 0 ? 0 : h;
                const float size = c.deepCornerFrost ? 105.f : 60.f;
                p.Glow(x,y,size,ColorF(0xAFDAFF,0.61f));
                for (int i = 0; i < 10; ++i) {
                    const float a = i*0.17f, u = sx*std::cos(a), v = sy*std::sin(a);
                    const float length = size*(0.7f+0.28f*std::sin(i*1.71f));
                    p.Line(x,y,x+u*length,y+v*length,0.9f,ColorF(0xE7FCFF,0.52f));
                    for (float t = 4; t < length; t += 4) {
                        const float b = 4+2*std::cos(t);
                        for (float d : {-b,b}) p.Line(x+u*t,y+v*t,x+u*(t+b)-v*d,y+v*(t+b)+u*d,
                                                       0.75f,ColorF(0xE7FCFF,0.45f));
                    }
                }
            }
        }
        if (c.showSnow) {
            const int density = static_cast<int>(c.snowDensity);
            const bool storm = c.snowStyle == SnowStyle::Snowstorm;
            const float wind = (storm ? 70.f : 9.f) + 8*density;
            const float drift = wind*time + (c.liveWeather ? 33*std::sin(time*0.8f) : 0);
            const int count = 42 + density*37 + (storm ? 40 : 0);
            for (int i = 0; i < count && i < static_cast<int>(m_heroFlakes.size()); ++i) {
                const auto& f = m_heroFlakes[i];
                const float x = std::fmod(w*f.x + drift*f.radius*0.55f + 10*std::sin(time+f.phase)+w,w);
                const float y = h*std::fmod(f.y + f.speed*time*(storm ? 1.8f : 1.0f), 1.0f);
                const auto color = ColorF(0xF1FAFF,f.alpha);
                if (c.snowStyle == SnowStyle::Classic && i%8 == 0)
                    DrawSnowShapeVector(ctx,c.snowShape,x,y,2+f.radius,f.phase+time*0.52f,color);
                else {
                    if (storm && i%3 == 0) p.Glow(x,y,f.radius*2.1f,ColorF(0xFFFFFF,0.44f));
                    p.Dot(x,y,f.radius*(storm ? 0.67f : 0.45f),color);
                }
            }
        }
        const float t = time - m_burstStart;
        if (c.showClickEffects && t >= 0 && t < 1.0f) {
            const float ox = w*m_burstOrigin.x, oy = h*m_burstOrigin.y;
            p.Glow(ox,oy,35,ColorF(0xFFE8B4,1-t));
            for (int i = 0; i < 45; ++i) {
                const float angle = 2.4f*i, r = (28+11*(i%6))*std::sqrt(t);
                const float dx = std::cos(angle)*r, dy = std::sin(angle)*r;
                const float x = ox+dx, y = oy+dy+25*t*t;
                if (c.clickEffectStyle != ClickEffectStyle::Fireworks && i%3 == 0)
                    DrawSnowShapeVector(ctx,c.snowShape,x,y,5,angle+t,ColorF(0xEEFCFF,1-t));
                else if (c.clickEffectStyle != ClickEffectStyle::Snowflakes)
                    p.Line(x-dx*0.22f,y-dy*0.22f,x,y,1.7f,ColorF(i%2 ? 0xFFCE69 : 0xFFF9F3,1-t));
            }
        }
        if (c.opacity < 1) ctx->PopLayer();
    }
    if (c.showClickEffects && !c.paused) {
        const auto button = RectF(12,h-40,155,h-11);
        m_brush->SetColor(ColorF(0x0A192B,0.82f));
        ctx->FillRoundedRectangle(RoundedRect(button,6,6),m_brush.Get());
        m_brush->SetColor(ColorF(0xFFFFFF,0.28f));
        ctx->DrawRoundedRectangle(RoundedRect(button,6,6),m_brush.Get());
        DrawCenteredIconText(ctx,button,ICON_Cursor,L"Проверить клик",m_tfButton.Get(),ColorF(0xFFFFFF));
        hits.push_back({CID_PREVIEW, HitKind::Preview, bounds, true, 0, 0, L"Нажмите в любой точке пейзажа"});
    }
    ctx->PopLayer();
    ctx->SetTransform(saved);
}
