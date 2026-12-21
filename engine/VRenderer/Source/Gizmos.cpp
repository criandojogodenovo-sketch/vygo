// VYGO Engine — VRenderer/Source/Gizmos.cpp

#include "VRenderer/Gizmos.hpp"

namespace vygo::vr
{

void GizmoLayer::AddWireBox(vc::math::Vec3 mn, vc::math::Vec3 mx, vc::math::Vec3 color)
{
    // 12 arestas do AABB
    const vc::math::Vec3 c000{mn.x, mn.y, mn.z}, c100{mx.x, mn.y, mn.z};
    const vc::math::Vec3 c010{mn.x, mx.y, mn.z}, c110{mx.x, mx.y, mn.z};
    const vc::math::Vec3 c001{mn.x, mn.y, mx.z}, c101{mx.x, mn.y, mx.z};
    const vc::math::Vec3 c011{mn.x, mx.y, mx.z}, c111{mx.x, mx.y, mx.z};

    AddWorldLine(c000, c100, color); AddWorldLine(c100, c110, color);
    AddWorldLine(c110, c010, color); AddWorldLine(c010, c000, color);
    AddWorldLine(c001, c101, color); AddWorldLine(c101, c111, color);
    AddWorldLine(c111, c011, color); AddWorldLine(c011, c001, color);
    AddWorldLine(c000, c001, color); AddWorldLine(c100, c101, color);
    AddWorldLine(c010, c011, color); AddWorldLine(c110, c111, color);
}

void GizmoLayer::AddTransformAxes(vc::math::Vec3 origin, f32 length, f32 alphaScale)
{
    const f32 s = alphaScale;
    AddWorldLine(origin, origin + vc::math::Vec3::Right() * length,
                 {0.90f * s, 0.16f * s, 0.20f * s});
    AddWorldLine(origin, origin + vc::math::Vec3::Up() * length,
                 {0.16f * s, 0.90f * s, 0.20f * s});
    AddWorldLine(origin, origin + vc::math::Vec3(0, 0, 1) * length,
                 {0.16f * s, 0.20f * s, 0.90f * s});
}

GeneratedMesh GizmoLayer::BuildFrameMesh() const
{
    GeneratedMesh m;
    m.vertices.reserve(m_lines.size() * 2);
    for (const Line& l : m_lines)
    {
        m.vertices.push_back({l.a.x, l.a.y, l.a.z, 0, 1, 0, l.color.x, l.color.y, l.color.z});
        m.vertices.push_back({l.b.x, l.b.y, l.b.z, 0, 1, 0, l.color.x, l.color.y, l.color.z});
    }
    return m;
}

} // namespace vygo::vr
