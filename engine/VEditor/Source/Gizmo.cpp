// VYGO Engine — VEditor/Source/Gizmo.cpp
// Implementação dos gizmos 3D: picking por distância raio-eixo e
// manipulação por projeção em plano. Testado unitariamente.

#include "VEditor/Gizmo.hpp"

#include <cmath>

namespace vygo::ved
{

using namespace vygo::vc::math;

namespace
{

const Vec3 kAxisColors[3] = {
    {0.91f, 0.22f, 0.28f}, // X vermelho VYGO
    {0.30f, 0.85f, 0.39f}, // Y verde
    {0.28f, 0.52f, 0.95f}  // Z azul
};

Vec3 AxisDir(int axis, const Mat4& world, GizmoSpace space)
{
    if (space == GizmoSpace::Global || axis < 0)
    {
        const Vec3 g[3] = {Vec3::Right(), Vec3::Up(), Vec3(0, 0, 1)};
        return g[axis < 0 || axis > 2 ? 0 : axis];
    }
    // local: colunas da matriz de rotação
    const Vec4 col = world * Vec4(axis == 0 ? 1.0f : 0.0f,
                                  axis == 1 ? 1.0f : 0.0f,
                                  axis == 2 ? 1.0f : 0.0f, 0.0f);
    Vec3 d{col.x, col.y, col.z};
    const f32 len = d.Length();
    return len > 1e-6f ? d * (1.0f / len) : Vec3::Up();
}

} // namespace

// ------------------------------------------------------------- ray helpers

f32 Gizmo::RayAxisDistance(const Ray& ray, const Vec3& axisOrigin,
                           const Vec3& axisDir, const Vec3& axisEnd,
                           f32* outAlong)
{
    // distância mínima entre o raio e o segmento [origin, end];
    // outAlong = parâmetro no segmento (0..1)
    const Vec3 u = ray.dir;                    // direção do raio (unit.)
    const Vec3 v = (axisEnd - axisOrigin);     // segmento
    const Vec3 w0 = ray.origin - axisOrigin;

    const f32 a = Vec3::Dot(u, u); // ~1
    const f32 b = Vec3::Dot(u, v);
    const f32 c = Vec3::Dot(v, v);
    const f32 d = Vec3::Dot(u, w0);
    const f32 e = Vec3::Dot(v, w0);

    const f32 denom = a * c - b * b;
    f32 sc, tc;
    if (std::abs(denom) < 1e-8f)
    {
        sc = 0.0f;
        tc = (b > c) ? d / b : e / c;
    }
    else
    {
        sc = (b * e - c * d) / denom;
        tc = (a * e - b * d) / denom;
    }

    // clamp ao segmento
    const f32 segLen = std::sqrt(c);
    tc = std::clamp(tc, 0.0f, segLen > 1e-6f ? segLen : 1.0f);
    // re-projetar sc (raio infinito — sem clamp)
    sc = sc;

    const Vec3 pRay = ray.origin + u * sc;
    const Vec3 pSeg = axisOrigin + v.Normalized() * tc;
    if (outAlong) *outAlong = segLen > 1e-6f ? tc / segLen : 0.0f;
    return (pRay - pSeg).Length();
}

// ------------------------------------------------------------------ picking

GizmoPick Gizmo::Pick(Tool tool, const Ray& ray, const Mat4& objectWorld,
                      bool touchMode) const
{
    GizmoPick pick;
    if (tool == Tool::Select) return pick;

    const Vec3 origin = [objectWorld]
    {
        const Vec4 o = objectWorld * Vec4(0, 0, 0, 1);
        return Vec3{o.x, o.y, o.z};
    }();
    const f32 touch = touchMode ? m_style.touchScale : 1.0f;

    if (tool == Tool::Move || tool == Tool::Scale)
    {
        const f32 radius = m_style.pickRadius * touch;
        f32 bestDist = 1e9f;
        for (int axis = 0; axis < 3; ++axis)
        {
            // eixo em espaço global (gizmo desenha em global ou rotação do
            // objeto em local — o picking usa a mesma convenção do desenho:
            // local usa as colunas da world matrix)
            const Vec3 dir = AxisDir(axis, objectWorld, GizmoSpace::Local);
            const Vec3 end = origin + dir * (tool == Tool::Scale
                                                 ? m_style.axisLength * 0.8f
                                                 : m_style.axisLength);
            f32 along = 0.0f;
            const f32 d = RayAxisDistance(ray, origin, dir, end, &along);
            if (d < radius && d < bestDist)
            {
                bestDist = d;
                pick.hovered = true;
                pick.axis = axis;
                pick.distance = along; // aproximação (ordenação por eixo)
            }
        }
    }
    else if (tool == Tool::Rotate)
    {
        // círculos nos 3 planos: interseção raio-plano, distância ao raio
        const f32 arc = m_style.rotatePickArc * touch;
        f32 best = 1e9f;
        for (int axis = 0; axis < 3; ++axis)
        {
            const Vec3 normal = AxisDir(axis, objectWorld, GizmoSpace::Local);
            const f32 denom = Vec3::Dot(ray.dir, normal);
            if (std::abs(denom) < 1e-6f) continue; // raio paralelo ao plano

            const f32 t = Vec3::Dot(origin - ray.origin, normal) / denom;
            if (t < 0.0f) continue; // atrás da câmara

            const Vec3 hit = ray.origin + ray.dir * t;
            const f32 distToCenter = (hit - origin).Length();
            const f32 rr = m_style.rotateRadius * touch;
            if (std::abs(distToCenter - rr) < arc && t < best)
            {
                best = t;
                pick.hovered = true;
                pick.axis = axis;
                pick.distance = t;
            }
        }
    }
    return pick;
}

// -------------------------------------------------------------------- drag

void Gizmo::BeginDrag(Tool tool, int axis, const Ray& ray,
                      const Vec3& objPos, const Quat& objRot,
                      const Vec3& objScale, GizmoSpace space)
{
    m_dragging = true;
    m_dragTool = tool;
    m_dragAxis = axis;
    m_dragSpace = space;
    m_startPos = objPos;
    m_startRot = objRot;
    m_startScale = objScale;

    if (tool == Tool::Move || tool == Tool::Scale)
    {
        m_dragAxisDir = AxisDir(axis, Mat4::Compose(objPos, objRot, Vec3::One()),
                                space == GizmoSpace::Local ? GizmoSpace::Local
                                                           : GizmoSpace::Global);
        // plano de drag: contém o eixo e é perpendicular à vista
        const Vec3 toCam = ray.origin - objPos;
        m_dragPlaneNormal = Vec3::Cross(m_dragAxisDir,
                                        Vec3::Cross(toCam, m_dragAxisDir));
        const f32 nLen = m_dragPlaneNormal.Length();
        m_dragPlaneNormal = nLen > 1e-6f ? m_dragPlaneNormal * (1.0f / nLen)
                                         : Vec3::Up();
        m_dragPlanePos = objPos;

        // interseção inicial raio-plano (t de referência)
        const f32 denom = Vec3::Dot(ray.dir, m_dragPlaneNormal);
        if (std::abs(denom) > 1e-6f)
        {
            const f32 t = Vec3::Dot(m_dragPlanePos - ray.origin, m_dragPlaneNormal) / denom;
            const Vec3 hit = ray.origin + ray.dir * std::max(t, 0.0f);
            m_dragStartT = Vec3::Dot(hit - m_dragPlanePos, m_dragAxisDir);
        }
        else
        {
            m_dragStartT = 0.0f;
        }
    }
    else if (tool == Tool::Rotate)
    {
        // ângulo inicial em torno do eixo, medido no plano perpendicular
        const Vec3 axisDir = AxisDir(axis, Mat4::Compose(objPos, objRot, Vec3::One()),
                                     GizmoSpace::Local);
        const Vec3 toCam = ray.origin - objPos;
        Vec3 planeN = Vec3::Cross(axisDir, Vec3::Cross(toCam, axisDir));
        const f32 nLen = planeN.Length();
        planeN = nLen > 1e-6f ? planeN * (1.0f / nLen) : Vec3::Up();

        const f32 denom = Vec3::Dot(ray.dir, planeN);
        if (std::abs(denom) > 1e-6f)
        {
            const f32 t = Vec3::Dot(objPos - ray.origin, planeN) / denom;
            m_startHitPoint = ray.origin + ray.dir * std::max(t, 0.0f);
        }
        else m_startHitPoint = objPos;

        // referências no plano do círculo
        Vec3 ref = Vec3::Cross(planeN, axisDir);
        const f32 rLen = ref.Length();
        ref = rLen > 1e-6f ? ref * (1.0f / rLen) : Vec3::Right();
        Vec3 ref2 = Vec3::Cross(axisDir, ref);
        const Vec3 v0 = m_startHitPoint - objPos;
        m_startAngle = std::atan2(Vec3::Dot(v0, ref2), Vec3::Dot(v0, ref));

        m_dragAxisDir = axisDir;
        m_dragPlaneNormal = planeN;
        m_dragPlanePos = objPos;
    }
}

bool Gizmo::Drag(const Ray& ray, Vec3* outPos, Quat* outRot, Vec3* outScale)
{
    if (!m_dragging) return false;

    if (m_dragTool == Tool::Move)
    {
        const f32 denom = Vec3::Dot(ray.dir, m_dragPlaneNormal);
        if (std::abs(denom) < 1e-6f) return false;
        const f32 t = Vec3::Dot(m_dragPlanePos - ray.origin, m_dragPlaneNormal) / denom;
        if (t < 0.0f) return false;
        const Vec3 hit = ray.origin + ray.dir * t;
        const f32 along = Vec3::Dot(hit - m_dragPlanePos, m_dragAxisDir);
        *outPos = m_startPos + m_dragAxisDir * (along - m_dragStartT);
        *outRot = m_startRot;
        *outScale = m_startScale;
        return true;
    }

    if (m_dragTool == Tool::Scale)
    {
        const f32 denom = Vec3::Dot(ray.dir, m_dragPlaneNormal);
        if (std::abs(denom) < 1e-6f) return false;
        const f32 t = Vec3::Dot(m_dragPlanePos - ray.origin, m_dragPlaneNormal) / denom;
        if (t < 0.0f) return false;
        const Vec3 hit = ray.origin + ray.dir * t;
        const f32 along = Vec3::Dot(hit - m_dragPlanePos, m_dragAxisDir);
        // fator de escala relativo ao movimento ao longo do eixo
        const f32 delta = (along - m_dragStartT);
        const f32 factor = std::clamp(1.0f + delta * 0.5f, 0.01f, 100.0f);
        if (m_dragAxis < 0 || m_dragAxis > 2) return false;
        Vec3 s = m_startScale;
        f32* vals = &s.x; // Vec3 é layout contíguo (x,y,z)
        vals[m_dragAxis] *= factor;
        *outPos = m_startPos;
        *outRot = m_startRot;
        *outScale = s;
        return true;
    }

    if (m_dragTool == Tool::Rotate)
    {
        const f32 denom = Vec3::Dot(ray.dir, m_dragPlaneNormal);
        if (std::abs(denom) < 1e-6f) return false;
        const f32 t = Vec3::Dot(m_dragPlanePos - ray.origin, m_dragPlaneNormal) / denom;
        const Vec3 hit = ray.origin + ray.dir * std::max(t, 0.0f);

        Vec3 ref = Vec3::Cross(m_dragPlaneNormal, m_dragAxisDir);
        const f32 rLen = ref.Length();
        ref = rLen > 1e-6f ? ref * (1.0f / rLen) : Vec3::Right();
        Vec3 ref2 = Vec3::Cross(m_dragAxisDir, ref);
        const Vec3 v = hit - m_dragPlanePos;
        const f32 angle = std::atan2(Vec3::Dot(v, ref2), Vec3::Dot(v, ref));
        f32 delta = angle - m_startAngle;
        // normalizar para [-pi, pi]
        while (delta > kPi) delta -= 2.0f * kPi;
        while (delta < -kPi) delta += 2.0f * kPi;

        // rotação delta em torno do eixo, aplicada à rotação inicial
        const Quat rotor = Quat::FromAxisAngle(m_dragAxisDir, delta);
        if (m_dragSpace == GizmoSpace::Global)
            *outRot = rotor * m_startRot;             // pré-multiplica: mundo
        else
            *outRot = m_startRot * rotor;             // pós-multiplica: local
        *outPos = m_startPos;
        *outScale = m_startScale;
        return true;
    }
    return false;
}

void Gizmo::EndDrag()
{
    m_dragging = false;
    m_dragAxis = -1;
}

// ------------------------------------------------------------------ desenho

std::vector<Gizmo::Line> Gizmo::BuildLines(Tool tool, const Mat4& objectWorld,
                                           int hoveredAxis, GizmoSpace space,
                                           Vec3 camPos) const
{
    std::vector<Line> lines;
    const Vec3 origin = [objectWorld]
    {
        const Vec4 o = objectWorld * Vec4(0, 0, 0, 1);
        return Vec3{o.x, o.y, o.z};
    }();

    if (tool == Tool::Move || tool == Tool::Scale)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            const Vec3 dir = AxisDir(axis, objectWorld, space);
            const f32 len = (tool == Tool::Scale) ? m_style.axisLength * 0.8f
                                                  : m_style.axisLength;
            const Vec3 end = origin + dir * len;
            const bool active = (axis == hoveredAxis);
            const Vec3 color = active ? Vec3(1.0f, 0.85f, 0.2f) // âmbar destaque
                                      : kAxisColors[axis];
            lines.push_back({origin, end, color});

            if (tool == Tool::Scale)
            {
                // caixa na ponta (3 linhas cruzadas simples)
                const Vec3 b = dir * m_style.scaleBoxSize;
                lines.push_back({end - b, end + b, color});
                const Vec3 perp1 = Vec3::Cross(dir, Vec3::Up()).Normalized()
                                        * m_style.scaleBoxSize;
                lines.push_back({end - perp1, end + perp1, color});
                const Vec3 perp2 = Vec3::Cross(dir, perp1).Normalized()
                                        * m_style.scaleBoxSize;
                lines.push_back({end - perp2, end + perp2, color});
            }
        }
    }
    else if (tool == Tool::Rotate)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            const Vec3 normal = AxisDir(axis, objectWorld, space);
            const Vec3 toCam = (camPos - origin).Normalized();
            Vec3 ref = Vec3::Cross(normal, toCam);
            const f32 rLen = ref.Length();
            if (rLen < 1e-4f) continue; // círculo de perfil — ignorar
            ref = ref * (1.0f / rLen);
            const Vec3 ref2 = Vec3::Cross(normal, ref);

            const f32 rr = m_style.rotateRadius;
            const bool active = (axis == hoveredAxis);
            const Vec3 color = active ? Vec3(1.0f, 0.85f, 0.2f)
                                      : kAxisColors[axis];
            const int segments = 48;
            Vec3 prev = origin + ref * rr;
            for (int i = 1; i <= segments; ++i)
            {
                const f32 a = (static_cast<f32>(i) / segments) * 2.0f * kPi;
                const Vec3 p = origin + (ref * std::cos(a) + ref2 * std::sin(a)) * rr;
                lines.push_back({prev, p, color});
                prev = p;
            }
        }
    }
    return lines;
}

} // namespace vygo::ved
