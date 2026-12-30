// VYGO Engine — VEditor/Source/ColliderDrawing.cpp
// FASE 4 (bloco 3): implementação dos wireframes dos colisores.

#include "VEditor/ColliderDrawing.hpp"

#include "VObjects/Object.hpp"
#include "VRenderer/Gizmos.hpp"

#include <algorithm>
#include <cmath>

namespace vygo::ved
{

using namespace vygo::vc::math;

namespace
{

/// Ângulos dos círculos (16 segmentos: nítido e barato).
constexpr int kCircleSegments = 16;

const Vec3 kColliderPurple{0.62f, 0.31f, 0.92f};   // roxo V-Collision
const Vec3 kColliderPurpleLight{0.80f, 0.62f, 1.0f}; // seleccionado (claro)
const Vec3 kColliderYellow{0.95f, 0.85f, 0.15f};  // trigger

/// Ponto LOCAL -> mundo por uma matriz dada.
inline Vec3 Through(const Mat4& m, const Vec3& p)
{
    const Vec4 q = m * Vec4(p, 1.0f);
    return {q.x, q.y, q.z};
}

} // namespace

Vec3 ColliderColor(bool selected, bool trigger)
{
    if (selected) return kColliderPurpleLight;
    if (trigger) return kColliderYellow;
    return kColliderPurple;
}

void BuildColliderWire(const vo::VObject& obj, const vo::VCollider& col,
                       bool selected, vr::GizmoLayer* normal,
                       vr::GizmoLayer* selectedLayer,
                       void* meshExtUser, MeshExtentsFn meshExtFn)
{
    if (normal == nullptr && selectedLayer == nullptr) return;
    vr::GizmoLayer* layer = selected ? selectedLayer : normal;
    if (layer == nullptr) layer = (normal != nullptr) ? normal
                                                       : selectedLayer;
    if (layer == nullptr) return;

    const Vec3 color = ColliderColor(selected, col.trigger);

    // ---- base da world matrix (colunas são m[col][row] na VYGO) ----
    const Mat4 world = obj.WorldMatrix();
    const Vec3 c0{world.m[0][0], world.m[0][1], world.m[0][2]};
    const Vec3 c1{world.m[1][0], world.m[1][1], world.m[1][2]};
    const Vec3 c2{world.m[2][0], world.m[2][1], world.m[2][2]};
    const Vec3 scale{std::max(c0.Length(), 1e-6f),
                     std::max(c1.Length(), 1e-6f),
                     std::max(c2.Length(), 1e-6f)};
    const Vec3 right = c0 / scale.x;
    const Vec3 up = c1 / scale.y;
    const Vec3 fwd = c2 / scale.z;

    // escala UNIFORME para formas convexas rotacionadas (esfera/cápsula/
    // plano): o maior eixo — a MESMA regra do Play (bloco 4), logo o
    // wireframe é WYSIWYG
    const f32 uScale = std::max(scale.x, std::max(scale.y, scale.z));

    // matriz com escala substituída pela uniforme (esfera/cápsula/plano)
    Mat4 unitWorld = world;
    {
        const Vec3 r = right * uScale, u = up * uScale, f = fwd * uScale;
        unitWorld.m[0][0] = r.x; unitWorld.m[0][1] = r.y; unitWorld.m[0][2] = r.z;
        unitWorld.m[1][0] = u.x; unitWorld.m[1][1] = u.y; unitWorld.m[1][2] = u.z;
        unitWorld.m[2][0] = f.x; unitWorld.m[2][1] = f.y; unitWorld.m[2][2] = f.z;
    }

    // caixa/malha seguem a escala POR EIXO do objecto (anisotrópica ok)
    const bool uniformShape = (col.shape == 1 || col.shape == 2 ||
                               col.shape == 3);
    const Mat4& m = uniformShape ? unitWorld : world;

    // rotação LOCAL do colisor + offset (aplicados ANTES da matriz)
    const Quat localRot = Quat::FromEulerDegrees(col.offsetEulerDeg);
    auto localPoint = [&](const Vec3& p) -> Vec3
    {
        return Through(m, localRot.Rotate(p) + col.offset);
    };

    switch (col.shape)
    {
    case 1: // ---------------------------------------- esfera (3 círculos)
    {
        const f32 r = std::max(col.size.x, 0.01f);
        const Vec3 c = localPoint(Vec3{});
        for (int axis = 0; axis < 3; ++axis)
        {
            Vec3 prev;
            for (int i = 0; i <= kCircleSegments; ++i)
            {
                const f32 a = kPi * 2.0f *
                    static_cast<f32>(i % kCircleSegments) / kCircleSegments;
                const f32 ca = std::cos(a), sa = std::sin(a);
                Vec3 dir;
                if (axis == 0) dir = right * ca + up * sa;
                else if (axis == 1) dir = right * ca + fwd * sa;
                else dir = up * ca + fwd * sa;
                const Vec3 w = c + dir * r;
                if (i > 0) layer->AddWorldLine(prev, w, color);
                prev = w;
            }
        }
        break;
    }
    case 2: // --------------------------------------------- cápsula (2 anéis)
    {
        const f32 r = std::max(col.size.x, 0.01f);
        const f32 hh = std::max(col.size.y, 0.0f);
        const Vec3 a = localPoint({0, hh, 0});
        const Vec3 b = localPoint({0, -hh, 0});
        for (int i = 0; i < kCircleSegments; ++i)
        {
            const f32 a0 = kPi * 2.0f * static_cast<f32>(i) / kCircleSegments;
            const f32 a1 = kPi * 2.0f * static_cast<f32>(i + 1) / kCircleSegments;
            const Vec3 d0 = right * (r * std::cos(a0)) +
                            fwd * (r * std::sin(a0));
            const Vec3 d1 = right * (r * std::cos(a1)) +
                            fwd * (r * std::sin(a1));
            layer->AddWorldLine(a + d0, a + d1, color);
            layer->AddWorldLine(b + d0, b + d1, color);
            if (i % 4 == 0) // 4 geratrizes ligam os anéis
                layer->AddWorldLine(a + d0, b + d0, color);
        }
        break;
    }
    case 3: // --------------------------------------- plano (quadrado + normal)
    {
        const f32 h = std::max(col.size.x, 0.05f);
        const Vec3 c0 = localPoint({-h, 0, -h});
        const Vec3 c1 = localPoint({h, 0, -h});
        const Vec3 c2 = localPoint({h, 0, h});
        const Vec3 c3 = localPoint({-h, 0, h});
        layer->AddWorldLine(c0, c1, color);
        layer->AddWorldLine(c1, c2, color);
        layer->AddWorldLine(c2, c3, color);
        layer->AddWorldLine(c3, c0, color);
        // seta da normal (+Y local): mostra a face sólida
        layer->AddWorldLine(localPoint(Vec3{}),
                           localPoint({0, h * 0.35f, 0}), color);
        break;
    }
    case 4: // ------------------------------------- malha (AABB do asset local)
    {
        Vec3 he{0.5f, 0.5f, 0.5f};
        if (meshExtFn != nullptr)
        {
            const Vec3 ext = meshExtFn(meshExtUser, col.meshName);
            if (ext.x > 0 && ext.y > 0 && ext.z > 0) he = ext;
        }
        Vec3 corner[8];
        for (int i = 0; i < 8; ++i)
            corner[i] = localPoint({(i & 1) ? he.x : -he.x,
                                    (i & 2) ? he.y : -he.y,
                                    (i & 4) ? he.z : -he.z});
        static constexpr int kEdges[12][2] = {
            {0,1},{2,3},{4,5},{6,7},{0,2},{1,3},{4,6},{5,7},
            {0,4},{1,5},{2,6},{3,7}};
        for (const auto& e : kEdges)
            layer->AddWorldLine(corner[e[0]], corner[e[1]], color);
        break;
    }
    default: // ------------------------------------------- caixa (12 arestas)
    {
        const Vec3& he = col.size;
        Vec3 corner[8];
        for (int i = 0; i < 8; ++i)
            corner[i] = localPoint({(i & 1) ? he.x : -he.x,
                                    (i & 2) ? he.y : -he.y,
                                    (i & 4) ? he.z : -he.z});
        static constexpr int kEdges[12][2] = {
            {0,1},{2,3},{4,5},{6,7},{0,2},{1,3},{4,6},{5,7},
            {0,4},{1,5},{2,6},{3,7}};
        for (const auto& e : kEdges)
            layer->AddWorldLine(corner[e[0]], corner[e[1]], color);
        break;
    }
    }
}

} // namespace vygo::ved
