// VYGO Engine — VEditor/Source/Gizmo.cpp
// Implementação dos gizmos 3D: picking por distância raio-eixo/círculo e
// manipulação por projeção em planos exatos. Testado unitariamente.
//
// MARCO 6:
//  - SizeScaleForDistance: o gizmo mantém tamanho aparente constante no
//    ecrã (tamanho mundial proporcional à distância da câmara);
//  - manipuladores de plano (Move, códigos 3..5) e escala uniforme
//    central (Scale, código 6);
//  - picking e desenho usam a MESMA convenção de espaço (Global/Local),
//    corrigindo o desacordo anterior (pick Local vs desenho Global);
//  - drag sobre planos EXATOS fixados no BeginDrag: a posição do objeto
//    nunca "salta" nem "regressa" — cada frame deriva do raio atual e do
//    estado inicial imutável (raiz do bug do salto, M6/FASE 4).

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

const Vec3 kAmber{1.0f, 0.85f, 0.2f}; // destaque (hover/arrasto)

/// Direção do eixo no espaço pedido (Global = eixos do mundo; Local =
/// colunas da rotação da world matrix do objeto).
Vec3 AxisDir(int axis, const Mat4& world, GizmoSpace space)
{
    if (space == GizmoSpace::Global || axis < 0)
    {
        const Vec3 g[3] = {Vec3::Right(), Vec3::Up(), Vec3(0, 0, 1)};
        return g[axis < 0 || axis > 2 ? 0 : axis];
    }
    // local: colunas da matriz de rotação (sem escala)
    const Vec4 col = world * Vec4(axis == 0 ? 1.0f : 0.0f,
                                  axis == 1 ? 1.0f : 0.0f,
                                  axis == 2 ? 1.0f : 0.0f, 0.0f);
    Vec3 d{col.x, col.y, col.z};
    const f32 len = d.Length();
    return len > 1e-6f ? d * (1.0f / len) : Vec3::Up();
}

/// Origem do gizmo (posição mundial do objeto).
Vec3 WorldOrigin(const Mat4& world)
{
    const Vec4 o = world * Vec4(0, 0, 0, 1);
    return Vec3{o.x, o.y, o.z};
}

/// Interseção raio-plano; devolve false se paralelo/atrás.
bool RayPlaneHit(const Ray& ray, const Vec3& planePos,
                 const Vec3& planeN, Vec3& outHit)
{
    const f32 denom = Vec3::Dot(ray.dir, planeN);
    if (std::abs(denom) < 1e-6f) return false;
    const f32 t = Vec3::Dot(planePos - ray.origin, planeN) / denom;
    if (t < 0.0f) return false;
    outHit = ray.origin + ray.dir * t;
    return true;
}

/// Par de eixos de um manipulador de plano (3=XY,4=YZ,5=ZX).
void PlaneAxes(int code, int& a1, int& a2)
{
    a1 = (code == 3) ? 0 : (code == 4) ? 1 : 2;
    a2 = (code == 3) ? 1 : (code == 4) ? 2 : 0;
}

} // namespace

// ------------------------------------------------------------- ray helpers

f32 Gizmo::RayAxisDistance(const Ray& ray, const Vec3& axisOrigin,
                           const Vec3& axisDir, const Vec3& axisEnd,
                           f32* outAlong)
{
    // distância mínima entre o raio e o segmento [origin, end];
    // outAlong = fração do segmento (0..1)
    // M6 FIX: tc é o parâmetro do vetor v COMPLETO (fração 0..1), não
    // uma distância mundial. O código anterior fazia pSeg = origin +
    // v̂*tc — com |v| != 1 deslocava o ponto por tc*(1-|v|) (até 0.12u):
    // disfarçado pelo pickRadius antigo, exposto pelo sizeScale M6.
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

    // clamp ao segmento (tc é fração do vetor v: 0..1)
    tc = std::clamp(tc, 0.0f, 1.0f);

    const Vec3 pRay = ray.origin + u * sc;
    const Vec3 pSeg = axisOrigin + v * tc; // world: v̂*(|v|*tc) == v*tc
    if (outAlong) *outAlong = tc;
    return (pRay - pSeg).Length();
}

// --------------------------------------------------- M6: raio do cursor

Ray ScreenPointToRay(f32 px, f32 py, f32 viewW, f32 viewH,
                     const Mat4& viewProj)
{
    // DPI-invariante: (px,py) e (viewW,viewH) no MESMO espaço => o mesmo
    // raio, qualquer que seja a escala (física/lógica). A conversão NDC
    // usa Vulkan Y-baixo (a projeção do CameraController já tem o flip).
    Ray ray;
    if (viewW <= 1e-3f || viewH <= 1e-3f) return ray;

    const f32 ndcX = (px / viewW) * 2.0f - 1.0f;
    const f32 ndcY = (py / viewH) * 2.0f - 1.0f;

    const Mat4 invVP = Mat4::Inverse(viewProj);
    const Vec4 nearPt = invVP * Vec4(ndcX, ndcY, 0.0f, 1.0f);
    const Vec4 farPt  = invVP * Vec4(ndcX, ndcY, 1.0f, 1.0f);

    const Vec3 p0{nearPt.x / nearPt.w, nearPt.y / nearPt.w, nearPt.z / nearPt.w};
    const Vec3 p1{farPt.x / farPt.w, farPt.y / farPt.w, farPt.z / farPt.w};

    ray.origin = p0;
    ray.dir = (p1 - p0).Normalized();
    return ray;
}

f32 Gizmo::SizeScaleForDistance(f32 cameraDistance, f32 referenceDistance)
{
    if (referenceDistance <= 1e-4f) return 1.0f;
    // tamanho mundial proporcional à distância => tamanho aparente
    // constante no ecrã; clamp evita gizmos micro/macro extremos
    return std::clamp(cameraDistance / referenceDistance, 0.30f, 4.0f);
}

// --------------------------------------------------- FASE5: mundo -> ecrã

Vec2 ProjectWorldToScreen(const Vec3& world, const Mat4& viewProj,
                          f32 viewW, f32 viewH)
{
    // inversa de ScreenPointToRay: clip -> NDC -> px (Y-baixo, Vulkan;
    // py==0 é o TOPO — o mesmo espaço do input do rato/toque)
    const Vec4 clip = viewProj * Vec4(world, 1.0f);
    if (std::abs(clip.w) < 1e-6f) return {-1e9f, -1e9f};
    const f32 ndcX = clip.x / clip.w;
    const f32 ndcY = clip.y / clip.w;
    return {(ndcX + 1.0f) * 0.5f * viewW,
            (ndcY + 1.0f) * 0.5f * viewH};
}

// ------------------------------------------------------------------ picking

GizmoPick Gizmo::Pick(Tool tool, const Ray& ray, const Mat4& objectWorld,
                      bool touchMode, GizmoSpace space,
                      const ScreenPick* touch) const
{
    GizmoPick pick;
    if (tool == Tool::Select) return pick;

    const Vec3 origin = WorldOrigin(objectWorld);
    const f32 touchMul = touchMode ? m_style.touchScale : 1.0f;
    // distância aproximada câmara->objeto (raio nasce no near plane)
    const f32 camDist = (ray.origin - origin).Length();
    const f32 ss = SizeScaleForDistance(camDist, m_style.referenceDistance);

    // ============================================ FASE5: toque em ECRÃ (dp)
    // Com contexto de ecrã: cada alça é avaliada pela distância NO
    // ECRÃ entre o dedo e a alça projectada — tolerância dp constante a
    // QUALQUER distância (o mundo já não entra na decisão) — e ganha a
    // alça MAIS PRÓXIMA do dedo.
    if (touch != nullptr)
    {
        const f32 tol = std::max(touch->tolPx, 1.0f);
        auto distPxTo = [&](const Vec3& world) -> f32
        {
            const Vec2 s = ProjectWorldToScreen(world, touch->viewProj,
                                                 touch->viewW, touch->viewH);
            const f32 dx = s.x - touch->px;
            const f32 dy = s.y - touch->py;
            return std::sqrt(dx * dx + dy * dy);
        };
        // px por unidade de mundo num ponto+direção (converte raios
        // locais de mundo para px no ecrã — tolerância constante)
        auto pxPerUnit = [&](const Vec3& at, const Vec3& dirUnit) -> f32
        {
            const Vec2 a = ProjectWorldToScreen(at, touch->viewProj,
                                                 touch->viewW, touch->viewH);
            const Vec2 b = ProjectWorldToScreen(at + dirUnit, touch->viewProj,
                                                 touch->viewW, touch->viewH);
            const f32 dx = b.x - a.x, dy = b.y - a.y;
            return std::sqrt(dx * dx + dy * dy);
        };
        // candidato: código da alça + distância px do dedo
        struct Cand { int axis; f32 distPx; };
        Cand cands[10];
        int nCands = 0;
        const f32 tolEff = tol; // dp->px (o caller já converteu)

        const f32 axisLen = m_style.axisLength * ss *
                            (tool == Tool::Scale ? 0.8f : 1.0f);

        if (tool == Tool::Move || tool == Tool::Scale)
        {
            // ---- escala uniforme (centro): círculo no plano da vista
            if (tool == Tool::Scale)
            {
                Vec3 viewN = (ray.origin - origin);
                const f32 vLen = viewN.Length();
                viewN = vLen > 1e-6f ? viewN * (1.0f / vLen) : Vec3::Up();
                // eixo "direita do ecrã" no plano da vista p/ medir o raio
                Vec3 right = Vec3::Cross(viewN, Vec3::Up());
                if (right.LengthSq() < 1e-6f)
                    right = Vec3::Cross(viewN, Vec3::Right());
                right = right.Normalized();
                const f32 r = m_style.uniformRadius * ss * touchMul;
                const f32 rPx = r * pxPerUnit(origin, right);
                const f32 dPx = distPxTo(origin);
                if (dPx <= rPx + tolEff)
                    cands[nCands++] = {6, std::max(dPx - rPx, 0.0f)};
            }

            // ---- eixos: distância px do dedo ao PONTO DO SEGMENTO
            // mais próximo do raio (onde o dedo "mira" na alça)
            const f32 startFrac = 0.16f;
            for (int axis = 0; axis < 3; ++axis)
            {
                const Vec3 dir = AxisDir(axis, objectWorld, space);
                const Vec3 end = origin + dir * axisLen;
                const Vec3 segStart = origin + dir * (axisLen * startFrac);
                f32 along = 0.0f;
                (void)RayAxisDistance(ray, segStart, dir, end, &along);
                const Vec3 pSeg = segStart + dir * ((end - segStart).Length()
                                                    * along);
                const f32 dPx = distPxTo(pSeg);
                if (dPx <= tolEff)
                    cands[nCands++] = {axis, dPx};
            }

            // ---- planos de movimento (só Move): quadrado entre eixos
            // (dentro => distância 0; fora => px até à borda)
            if (tool == Tool::Move)
            {
                for (int code = 3; code <= 5; ++code)
                {
                    int a1, a2;
                    PlaneAxes(code, a1, a2);
                    const Vec3 d1 = AxisDir(a1, objectWorld, space);
                    const Vec3 d2 = AxisDir(a2, objectWorld, space);
                    const Vec3 n = Vec3::Cross(d1, d2);
                    const f32 nLen = n.Length();
                    if (nLen < 1e-6f) continue;
                    Vec3 hit;
                    if (!RayPlaneHit(ray, origin, n * (1.0f / nLen), hit))
                        continue;
                    const f32 u = Vec3::Dot(hit - origin, d1);
                    const f32 v = Vec3::Dot(hit - origin, d2);
                    const f32 lo = m_style.planeHandleMin * axisLen;
                    const f32 hi = m_style.planeHandleMax * axisLen;
                    f32 distPx = 0.0f;
                    if (u < lo || u > hi || v < lo || v > hi)
                    {
                        // fora do quadrado: distância mundo à borda
                        // convertida em px localmente no hit
                        const f32 du = std::max(std::max(lo - u, u - hi), 0.0f);
                        const f32 dv = std::max(std::max(lo - v, v - hi), 0.0f);
                        const f32 distW = std::sqrt(du * du + dv * dv);
                        distPx = distW * pxPerUnit(hit, d1);
                    }
                    if (distPx <= tolEff)
                        cands[nCands++] = {code, distPx};
                }
            }
        }
        else if (tool == Tool::Rotate)
        {
            // anéis: distância px do dedo ao ponto do ANEL mais próximo
            // do hit do raio no plano do anel
            const f32 rr = m_style.rotateRadius * ss;
            for (int axis = 0; axis < 3; ++axis)
            {
                const Vec3 normal = AxisDir(axis, objectWorld, space);
                const f32 denom = Vec3::Dot(ray.dir, normal);
                if (std::abs(denom) < 1e-6f) continue;
                const f32 t = Vec3::Dot(origin - ray.origin, normal) / denom;
                if (t < 0.0f) continue;
                const Vec3 hit = ray.origin + ray.dir * t;
                Vec3 radial = hit - origin;
                const f32 rl = radial.Length();
                radial = rl > 1e-6f ? radial * (1.0f / rl)
                                    : AxisDir((axis + 1) % 3, objectWorld,
                                              space);
                const Vec3 ringPt = origin + radial * rr;
                const f32 dPx = distPxTo(ringPt);
                if (dPx <= tolEff)
                    cands[nCands++] = {axis, dPx};
            }
        }

        // alça MAIS PRÓXIMA do dedo (empate: a primeira listada — a
        // ordem acima favorece uniforme < eixos < planos, como no rato)
        if (nCands > 0)
        {
            int best = 0;
            for (int i = 1; i < nCands; ++i)
                if (cands[i].distPx < cands[best].distPx) best = i;
            pick.hovered = true;
            pick.axis = cands[best].axis;
            pick.distance = cands[best].distPx;
        }
        return pick;
    }

    // ===================================== rato (unidades do mundo, M6/A3)
    if (tool == Tool::Move || tool == Tool::Scale)
    {
        const f32 axisLen = m_style.axisLength * ss *
                            (tool == Tool::Scale ? 0.8f : 1.0f);

        // ---- escala uniforme (centro) — só Scale; testado primeiro:
        // o quadrado central fica visualmente "por cima" dos eixos
        if (tool == Tool::Scale)
        {
            Vec3 viewN = (ray.origin - origin);
            const f32 vLen = viewN.Length();
            viewN = vLen > 1e-6f ? viewN * (1.0f / vLen) : Vec3::Up();
            Vec3 hit;
            if (RayPlaneHit(ray, origin, viewN, hit))
            {
                const f32 r = m_style.uniformRadius * ss * touchMul;
                if ((hit - origin).Length() < r)
                {
                    pick.hovered = true;
                    pick.axis = 6;
                    return pick;
                }
            }
        }

        // ---- eixos (segmento ignora a zona central: 0.16..1 do eixo)
        const f32 startFrac = 0.16f;
        f32 bestDist = 1e9f;
        const f32 axisRadius = m_style.pickRadius * ss * touchMul;
        for (int axis = 0; axis < 3; ++axis)
        {
            const Vec3 dir = AxisDir(axis, objectWorld, space);
            const Vec3 end = origin + dir * axisLen;
            const Vec3 segStart = origin + dir * (axisLen * startFrac);
            f32 along = 0.0f;
            const f32 d = RayAxisDistance(ray, segStart, dir, end, &along);
            if (d < axisRadius && d < bestDist)
            {
                bestDist = d;
                pick.hovered = true;
                pick.axis = axis;
                pick.distance = along;
            }
        }
        if (pick.hovered) return pick;

        // ---- planos de movimento (só Move): quadrado entre os eixos
        if (tool == Tool::Move)
        {
            for (int code = 3; code <= 5; ++code)
            {
                int a1, a2;
                PlaneAxes(code, a1, a2);
                const Vec3 d1 = AxisDir(a1, objectWorld, space);
                const Vec3 d2 = AxisDir(a2, objectWorld, space);
                const Vec3 n = Vec3::Cross(d1, d2);
                const f32 nLen = n.Length();
                if (nLen < 1e-6f) continue;
                Vec3 hit;
                if (!RayPlaneHit(ray, origin, n * (1.0f / nLen), hit))
                    continue;
                const f32 u = Vec3::Dot(hit - origin, d1);
                const f32 v = Vec3::Dot(hit - origin, d2);
                const f32 lo = m_style.planeHandleMin * axisLen;
                const f32 hi = m_style.planeHandleMax * axisLen;
                if (u >= lo && u <= hi && v >= lo && v <= hi)
                {
                    pick.hovered = true;
                    pick.axis = code;
                    return pick;
                }
            }
        }
    }
    else if (tool == Tool::Rotate)
    {
        // círculos nos 3 planos: interseção raio-plano, distância ao anel
        const f32 arc = m_style.rotatePickArc * ss * touchMul;
        const f32 rr = m_style.rotateRadius * ss;
        f32 best = 1e9f;
        for (int axis = 0; axis < 3; ++axis)
        {
            const Vec3 normal = AxisDir(axis, objectWorld, space);
            const f32 denom = Vec3::Dot(ray.dir, normal);
            if (std::abs(denom) < 1e-6f) continue; // raio paralelo ao plano

            const f32 t = Vec3::Dot(origin - ray.origin, normal) / denom;
            if (t < 0.0f) continue; // atrás da câmara

            const Vec3 hit = ray.origin + ray.dir * t;
            const f32 distToCenter = (hit - origin).Length();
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
    m_dragPlanePos = objPos;

    if (tool == Tool::Move)
    {
        if (axis >= 0 && axis <= 2)
        {
            // eixo: plano contém o eixo e é perpendicular à vista
            m_dragAxisDir = AxisDir(axis, Mat4::Compose(objPos, objRot, Vec3::One()),
                                    space);
            const Vec3 toCam = ray.origin - objPos;
            m_dragPlaneNormal = Vec3::Cross(m_dragAxisDir,
                                            Vec3::Cross(toCam, m_dragAxisDir));
            const f32 nLen = m_dragPlaneNormal.Length();
            m_dragPlaneNormal = nLen > 1e-6f
                ? m_dragPlaneNormal * (1.0f / nLen) : Vec3::Up();
            Vec3 hit;
            m_dragStartT = (RayPlaneHit(ray, m_dragPlanePos,
                                        m_dragPlaneNormal, hit))
                ? Vec3::Dot(hit - m_dragPlanePos, m_dragAxisDir) : 0.0f;
        }
        else if (axis >= 3 && axis <= 5)
        {
            // plano de movimento: plano exato dos dois eixos; o arrasto
            // aplica o delta do ponto de interseção (sem salto: o plano é
            // fixado no objeto no instante do agarre)
            int a1, a2;
            PlaneAxes(axis, a1, a2);
            m_dragAxisDir = AxisDir(a1, Mat4::Compose(objPos, objRot, Vec3::One()),
                                    space);
            const Vec3 d2 = AxisDir(a2, Mat4::Compose(objPos, objRot, Vec3::One()),
                                    space);
            Vec3 n = Vec3::Cross(m_dragAxisDir, d2);
            const f32 nLen = n.Length();
            m_dragPlaneNormal = nLen > 1e-6f ? n * (1.0f / nLen) : Vec3::Up();
            if (!RayPlaneHit(ray, m_dragPlanePos, m_dragPlaneNormal,
                             m_startHitPoint))
                m_startHitPoint = objPos;
        }
    }
    else if (tool == Tool::Scale)
    {
        if (axis >= 0 && axis <= 2)
        {
            // eixo: como Move (plano contém o eixo, ⟂ vista)
            m_dragAxisDir = AxisDir(axis, Mat4::Compose(objPos, objRot, Vec3::One()),
                                    space);
            const Vec3 toCam = ray.origin - objPos;
            m_dragPlaneNormal = Vec3::Cross(m_dragAxisDir,
                                            Vec3::Cross(toCam, m_dragAxisDir));
            const f32 nLen = m_dragPlaneNormal.Length();
            m_dragPlaneNormal = nLen > 1e-6f
                ? m_dragPlaneNormal * (1.0f / nLen) : Vec3::Up();
            Vec3 hit;
            m_dragStartT = (RayPlaneHit(ray, m_dragPlanePos,
                                        m_dragPlaneNormal, hit))
                ? Vec3::Dot(hit - m_dragPlanePos, m_dragAxisDir) : 0.0f;
        }
        else if (axis == 6)
        {
            // uniforme: plano ⟂ vista pelo centro; fator = distância
            // radial ao centro (arrastar para fora = crescer)
            Vec3 viewN = ray.origin - objPos;
            const f32 vLen = viewN.Length();
            m_dragPlaneNormal = vLen > 1e-6f ? viewN * (1.0f / vLen) : Vec3::Up();
            if (!RayPlaneHit(ray, m_dragPlanePos, m_dragPlaneNormal,
                             m_startHitPoint))
                m_startHitPoint = objPos;
        }
    }
    else if (tool == Tool::Rotate)
    {
        // FASE1/P0.1: o plano de arrasto é o PLANO DO CÍRCULO — normal =
        // eixo de rotação. O código anterior usava o plano "perpendicular
        // à vista que contém o eixo" (Cross(axis, Cross(toCam, axis))): o
        // vetor medido vivia nesse plano e a componente em ref2 (=normal
        // do círculo) era SEMPRE ~0 => atan2 degenerava para 0/±180° —
        // a rotação só "saltava" entre dois ângulos.
        const Vec3 axisDir = AxisDir(axis, Mat4::Compose(objPos, objRot, Vec3::One()),
                                     space);
        m_dragAxisDir = axisDir;
        m_dragPlanePos = objPos;
        m_dragPlaneNormal = axisDir; // plano do círculo: normal = eixo

        // caso "visto de lado": eixo quase paralelo à direção da câmara
        // => o círculo é visto de perfil, o raio quase não o atravessa e
        // o ângulo medido é ruído. Marcar degenerado: o Drag mantém a
        // rotação inicial (sem saltos) enquanto não houver interseção
        // estável. O utilizador pode orbitar ligeiro e voltar a agarrar.
        const Vec3 toCamDir = (ray.origin - objPos).Normalized();
        m_dragDegenerate =
            std::abs(Vec3::Dot(axisDir, toCamDir)) > 0.985f; // <10° de perfil

        // base fixa no plano do círculo (ortogonal ao eixo):
        // ref = direção "ângulo 0", ref2 = "+90°". Escolha determinística
        // (não alinhada com o eixo) para o referencial não "girar" entre
        // BeginDrag e Drag.
        Vec3 seed = std::abs(axisDir.y) < 0.9f ? Vec3::Up() : Vec3::Right();
        Vec3 ref = Vec3::Cross(axisDir, seed);
        const f32 rLen = ref.Length();
        ref = rLen > 1e-6f ? ref * (1.0f / rLen) : Vec3::Right();
        Vec3 ref2 = Vec3::Cross(axisDir, ref);
        const f32 r2Len = ref2.Length();
        ref2 = r2Len > 1e-6f ? ref2 * (1.0f / r2Len) : Vec3::Up();
        m_dragRef = ref;
        m_dragRef2 = ref2;

        if (!RayPlaneHit(ray, objPos, m_dragPlaneNormal, m_startHitPoint))
            m_startHitPoint = objPos;

        const Vec3 v0 = m_startHitPoint - objPos;
        m_startAngle = std::atan2(Vec3::Dot(v0, ref2), Vec3::Dot(v0, ref));
    }
}

bool Gizmo::Drag(const Ray& ray, Vec3* outPos, Quat* outRot, Vec3* outScale)
{
    if (!m_dragging) return false;

    if (m_dragTool == Tool::Move)
    {
        if (m_dragAxis >= 0 && m_dragAxis <= 2)
        {
            Vec3 hit;
            if (!RayPlaneHit(ray, m_dragPlanePos, m_dragPlaneNormal, hit))
                return false;
            const f32 along = Vec3::Dot(hit - m_dragPlanePos, m_dragAxisDir);
            *outPos = m_startPos + m_dragAxisDir * (along - m_dragStartT);
            *outRot = m_startRot;
            *outScale = m_startScale;
            return true;
        }
        if (m_dragAxis >= 3 && m_dragAxis <= 5)
        {
            // plano: delta do ponto de interseção no plano fixado
            Vec3 hit;
            if (!RayPlaneHit(ray, m_dragPlanePos, m_dragPlaneNormal, hit))
                return false;
            *outPos = m_startPos + (hit - m_startHitPoint);
            *outRot = m_startRot;
            *outScale = m_startScale;
            return true;
        }
        return false;
    }

    if (m_dragTool == Tool::Scale)
    {
        if (m_dragAxis >= 0 && m_dragAxis <= 2)
        {
            Vec3 hit;
            if (!RayPlaneHit(ray, m_dragPlanePos, m_dragPlaneNormal, hit))
                return false;
            const f32 along = Vec3::Dot(hit - m_dragPlanePos, m_dragAxisDir);
            // fator de escala relativo ao movimento ao longo do eixo
            const f32 delta = (along - m_dragStartT);
            const f32 factor = std::clamp(1.0f + delta * 0.5f, 0.01f, 100.0f);
            Vec3 s = m_startScale;
            f32* vals = &s.x; // Vec3 é layout contíguo (x,y,z)
            vals[m_dragAxis] *= factor;
            *outPos = m_startPos;
            *outRot = m_startRot;
            *outScale = s;
            return true;
        }
        if (m_dragAxis == 6)
        {
            // uniforme: fator radial em torno do centro no plano da vista
            Vec3 hit;
            if (!RayPlaneHit(ray, m_dragPlanePos, m_dragPlaneNormal, hit))
                return false;
            const f32 r0 = (m_startHitPoint - m_startPos).Length();
            const f32 r1 = (hit - m_startPos).Length();
            if (r0 < 0.05f) return false; // agarrou demasiado no centro
            const f32 factor = std::clamp(r1 / r0, 0.01f, 100.0f);
            *outPos = m_startPos;
            *outRot = m_startRot;
            *outScale = m_startScale * factor;
            return true;
        }
        return false;
    }

    if (m_dragTool == Tool::Rotate)
    {
        // FASE1/P0.1: ângulo medido no plano do círculo (normal=eixo) com
        // a MESMA base fixa do BeginDrag (m_dragRef/m_dragRef2). Se o
        // raio está quase paralelo ao plano (visto de lado), a medição é
        // instável: manter o TRS atual (sem salto) em vez de ruído.
        if (m_dragDegenerate)
        {
            *outPos = m_startPos;
            *outRot = m_startRot;
            *outScale = m_startScale;
            return true; // drag "vivo" mas sem mudança (estável)
        }
        Vec3 hit;
        if (!RayPlaneHit(ray, m_dragPlanePos, m_dragPlaneNormal, hit))
            return false;

        const Vec3 v = hit - m_dragPlanePos;
        const f32 angle = std::atan2(Vec3::Dot(v, m_dragRef2),
                                     Vec3::Dot(v, m_dragRef));
        f32 delta = angle - m_startAngle;
        // normalizar para [-pi, pi]
        while (delta > kPi) delta -= 2.0f * kPi;
        while (delta < -kPi) delta += 2.0f * kPi;

        // rejeitar medição ruídosa: interseção longe do raio do círculo
        // (dedo arrastou para fora do anel) => manter último ângulo não
        // salta (a interseção existe mas está a distâncias absurdas do
        // centro quando o raio rasante)
        const f32 hitRadius = v.Length();
        const f32 expected = m_style.rotateRadius *
            SizeScaleForDistance((ray.origin - m_dragPlanePos).Length(),
                                 m_style.referenceDistance) * 4.0f;
        if (hitRadius > expected)
        {
            *outPos = m_startPos;
            *outRot = m_startRot;
            *outScale = m_startScale;
            return true;
        }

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
    const Vec3 origin = WorldOrigin(objectWorld);
    const f32 ss = SizeScaleForDistance((camPos - origin).Length(),
                                        m_style.referenceDistance);
    const auto axisColor = [hoveredAxis](int axis, const Vec3& base)
    {
        return (axis == hoveredAxis) ? kAmber : base;
    };

    if (tool == Tool::Move || tool == Tool::Scale)
    {
        const f32 axisLen = m_style.axisLength * ss *
                            (tool == Tool::Scale ? 0.8f : 1.0f);

        // 1) os três eixos (X,Y,Z por ordem — os testes dependem dela)
        for (int axis = 0; axis < 3; ++axis)
        {
            const Vec3 dir = AxisDir(axis, objectWorld, space);
            const Vec3 end = origin + dir * axisLen;
            lines.push_back({origin, end, axisColor(axis, kAxisColors[axis])});
        }

        if (tool == Tool::Move)
        {
            // 2) setas (chevrons DUPLAS) nas pontas — P2: pontas mais
            //    visíveis (o alvo do dedo; uma única linha em ângulo
            //    rasante era difícil de ver/tocar)
            for (int axis = 0; axis < 3; ++axis)
            {
                const Vec3 dir = AxisDir(axis, objectWorld, space);
                const Vec3 end = origin + dir * axisLen;
                const Vec3 toCam = (camPos - origin).Normalized();
                Vec3 perp = Vec3::Cross(dir, toCam);
                const f32 pLen = perp.Length();
                if (pLen < 1e-4f) continue;
                perp = perp * (1.0f / pLen);
                const f32 head = 0.16f * ss;
                const f32 back = 0.22f * ss;
                const Vec3 c = axisColor(axis, kAxisColors[axis]);
                lines.push_back({end - dir * back + perp * head, end, c});
                lines.push_back({end - dir * back - perp * head, end, c});
                // P2: 2.º chevron (dobrado) — ponta inequívoca
                const f32 head2 = 0.26f * ss;
                const f32 back2 = 0.36f * ss;
                lines.push_back({end - dir * back2 + perp * head2, end, c});
                lines.push_back({end - dir * back2 - perp * head2, end, c});
            }
            // 3) quadros dos planos de movimento (entre eixos)
            for (int code = 3; code <= 5; ++code)
            {
                int a1, a2;
                PlaneAxes(code, a1, a2);
                const Vec3 d1 = AxisDir(a1, objectWorld, space);
                const Vec3 d2 = AxisDir(a2, objectWorld, space);
                const f32 lo = m_style.planeHandleMin * axisLen;
                const f32 hi = m_style.planeHandleMax * axisLen;
                const Vec3 p00 = origin + d1 * lo + d2 * lo;
                const Vec3 p10 = origin + d1 * hi + d2 * lo;
                const Vec3 p11 = origin + d1 * hi + d2 * hi;
                const Vec3 p01 = origin + d1 * lo + d2 * hi;
                const bool active = (code == hoveredAxis);
                const Vec3 c = active ? kAmber
                    : (kAxisColors[a1] + kAxisColors[a2]) * 0.5f;
                // M9/A4: SEM diagonal — o quadrado fechado é o handle
                // (como editores 3D standard); a diagonal era a causa dos
                // "triângulos inesperados" que atravessavam os objetos.
                lines.push_back({p00, p10, c});
                lines.push_back({p10, p11, c});
                lines.push_back({p11, p01, c});
                lines.push_back({p01, p00, c});
            }
        }
        else // Scale
        {
            // caixas nas pontas (3 linhas cruzadas por eixo) + P2: CHEVRON
            // de seta na ponta (o 'cubo' de 3 cruzes era pequeno/rasante —
            // a ponta do eixo de escala agora tem forma de seta inequívoca)
            for (int axis = 0; axis < 3; ++axis)
            {
                const Vec3 dir = AxisDir(axis, objectWorld, space);
                const Vec3 end = origin + dir * axisLen;
                const Vec3 c = axisColor(axis, kAxisColors[axis]);
                const Vec3 b = dir * (m_style.scaleBoxSize * ss);
                lines.push_back({end - b, end + b, c});
                const Vec3 perp1 = Vec3::Cross(dir, Vec3::Up()).Normalized()
                                        * (m_style.scaleBoxSize * ss);
                lines.push_back({end - perp1, end + perp1, c});
                const Vec3 perp2 = Vec3::Cross(dir, perp1).Normalized()
                                        * (m_style.scaleBoxSize * ss);
                lines.push_back({end - perp2, end + perp2, c});
                // P2: seta (chevron) na direção do eixo, no plano da vista
                const Vec3 toCamS = (camPos - origin).Normalized();
                Vec3 perpV = Vec3::Cross(dir, toCamS);
                const f32 pvLen = perpV.Length();
                if (pvLen > 1e-4f)
                {
                    perpV = perpV * (1.0f / pvLen);
                    const f32 head = 0.14f * ss;
                    const f32 back = 0.20f * ss;
                    lines.push_back({end - dir * back + perpV * head, end, c});
                    lines.push_back({end - dir * back - perpV * head, end, c});
                }
            }
            // quadrado central: escala uniforme
            {
                const Vec3 toCam = (camPos - origin);
                const f32 vLen = toCam.Length();
                const Vec3 viewN = vLen > 1e-6f ? toCam * (1.0f / vLen)
                                                : Vec3::Up();
                Vec3 b1 = Vec3::Cross(viewN, Vec3::Up());
                f32 bl = b1.Length();
                if (bl < 1e-4f) b1 = Vec3::Right();
                else b1 = b1 * (1.0f / bl);
                const Vec3 b2 = Vec3::Cross(viewN, b1);
                const f32 r = m_style.uniformRadius * ss;
                const Vec3 q00 = origin - b1 * r - b2 * r;
                const Vec3 q10 = origin + b1 * r - b2 * r;
                const Vec3 q11 = origin + b1 * r + b2 * r;
                const Vec3 q01 = origin - b1 * r + b2 * r;
                const Vec3 c = (hoveredAxis == 6) ? kAmber
                    : (kAxisColors[0] + kAxisColors[1] + kAxisColors[2]) / 3.0f;
                // M9/A4: sem diagonal central (mesma correção dos planos)
                lines.push_back({q00, q10, c});
                lines.push_back({q10, q11, c});
                lines.push_back({q11, q01, c});
                lines.push_back({q01, q00, c});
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

            const f32 rr = m_style.rotateRadius * ss;
            const Vec3 color = axisColor(axis, kAxisColors[axis]);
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
