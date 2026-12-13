#include "renderer.h"

#include <algorithm>
#include <cmath>
#include <random>

namespace {

// Two texels per logical pixel of the largest frost patch. The four corners
// share one texture array across monitors, independent of the live melt map.
constexpr int kScale = 2;
constexpr int kWidth = 560 * kScale;
constexpr int kHeight = 410 * kScale;

struct Point {
    float x, y;
};

class FrostPattern {
public:
    const uint8_t* Generate(uint32_t seed) {
        rng.seed(seed);
        std::fill(mask.begin(), mask.end(), uint8_t{0});

        // Sweep out from the corner, then sprout smaller fans along each edge.
        const float turn = Range(-0.55f, 0.55f);
        Branch({-6, -4}, 0.67f - 0.7f * turn, Range(120, 173), turn, 0.94f, 2);
        for (int side = 0; side < 2; ++side) {
            const float edge = side ? 410.0f : 560.0f;
            const float root = Range(48, 101);
            const float sweep = Range(0.1f, 0.64f);
            Branch(side ? Point{-5, root} : Point{root, -5}, side ? 1.571f - sweep : sweep,
                   Range(142, 223), side ? 0.74f : -0.74f, 0.73f, 2);
            for (float x = Range(0, 20); x < edge; x += Range(42, 84)) {
                const Point start = side ? Point{-4, x} : Point{x, -4};
                const float angle = Range(0.25f, 0.96f);
                const float len = Range(68, 166) * (1.0f - 0.38f * x / edge);
                Branch(start, side ? 1.571f - angle : angle, len, Range(-0.92f, 0.92f), Range(0.54f, 0.94f), 2);
            }
            for (float x = 0; x < edge; x += Range(7, 24)) {
                const Point start = side ? Point{-1, x} : Point{x, -1};
                Branch(start, Range(-0.2f, 1.8f), Range(14, 63), Range(-0.6f, 0.6f), Range(0.40f, 0.90f), 1);
            }
        }
        return mask.data();
    }

private:
    float Range(float lo, float hi) {
        return lo + (hi - lo) * std::generate_canonical<float, 24>(rng);
    }

    // Rasterize short tapered strokes with subpixel coverage. Keep the
    // brightest overlapping needle so that dense roots stay translucent.
    void Stroke(Point a, Point b, float radiusA, float radiusB, float intensity) {
        a = {a.x * kScale, a.y * kScale};
        b = {b.x * kScale, b.y * kScale};
        const float dx = b.x - a.x, dy = b.y - a.y;
        const float inv = 1.0f / std::max(dx * dx + dy * dy, 0.001f);
        const float pad = std::max(radiusA, radiusB) * kScale + 1.0f;
        const int x0 = std::max(0, static_cast<int>(std::min(a.x, b.x) - pad));
        const int x1 = std::min(kWidth - 1, static_cast<int>(std::max(a.x, b.x) + pad));
        const int y0 = std::max(0, static_cast<int>(std::min(a.y, b.y) - pad));
        const int y1 = std::min(kHeight - 1, static_cast<int>(std::max(a.y, b.y) + pad));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const float px = x + 0.5f - a.x, py = y + 0.5f - a.y;
                const float t = std::clamp((px * dx + py * dy) * inv, 0.0f, 1.0f);
                const float rx = px - t * dx, ry = py - t * dy;
                const float radius = std::lerp(radiusA, radiusB, t) * kScale;
                const float coverage = std::clamp(radius + 0.5f - std::sqrt(rx * rx + ry * ry), 0.0f, 1.0f);
                uint8_t& texel = mask[y * kWidth + x];
                texel = std::max(texel, static_cast<uint8_t>(255.0f * intensity * coverage));
            }
        }
    }

    void Branch(Point p, float angle, float length, float bend, float intensity, int depth) {
        const float radius = std::clamp(length * 0.012f, 0.32f, 0.96f);
        const int steps = depth == 0 ? 1 : std::max(3, static_cast<int>(length / Range(1.7f, 3.8f)));
        const float step = length / steps;
        const float fork = Range(0.46f, 0.98f);
        const float span = Range(0.21f, 0.40f);
        const float bias = Range(-0.42f, 0.42f);
        for (int j = 0; j < steps; ++j) {
            const float u = static_cast<float>(j + 1) / steps;
            const float direction = angle + bend * u;
            const float advance = step * Range(0.70f, 1.30f);
            const Point next{p.x + advance * std::cos(direction), p.y + advance * std::sin(direction)};
            Stroke(p, next, radius * (1.0f - 0.85f * j / steps), radius * (1.0f - 0.85f * u), intensity);
            p = next;
            if (!depth || j + 1 == steps) continue;

            for (float side : {-1.0f, 1.0f}) {
                if (Range(0, 1) < 0.19f) continue;
                const float extent = length * span * (1.0f + side * bias) * (1.0f - u * u) * Range(0.40f, 1.17f);
                if (extent < 1.5f) continue;
                const float childAngle = direction + side * (fork + Range(-0.11f, 0.11f));
                Branch(p, childAngle, extent, -side * Range(0, 0.34f), intensity * Range(0.64f, 1.0f), depth - 1);
            }
        }
    }

    std::minstd_rand rng;
    std::vector<uint8_t> mask = std::vector<uint8_t>(kWidth * kHeight);
};

} // namespace

bool OverlayRenderer::CreateFrostPattern() {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = kWidth;
    desc.Height = kHeight;
    desc.MipLevels = 4;
    desc.ArraySize = 4;
    desc.Format = DXGI_FORMAT_R8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    if (FAILED(m_device->CreateTexture2D(&desc, nullptr, &texture))) return false;
    if (FAILED(m_device->CreateShaderResourceView(texture.Get(), nullptr, &m_frostPatternSrv))) return false;

    FrostPattern pattern;
    for (UINT c = 0; c < desc.ArraySize; ++c) {
        m_context->UpdateSubresource(texture.Get(), D3D11CalcSubresource(0, c, desc.MipLevels), nullptr,
                                     pattern.Generate(0x35AF1u + 7919u * c), kWidth, 0);
    }
    m_context->GenerateMips(m_frostPatternSrv.Get());
    return true;
}
