// VYGO Engine — VObjects/Object.hpp
// VObject: entidade de cena com componentes. Sem herança excessiva:
// comportamentos vivem em componentes reutilizáveis.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Macros.hpp"
#include "VCore/Math.hpp"
#include "VCore/ObjectPool.hpp"

#include <memory>
#include <string>
#include <vector>

namespace vygo::vo
{

class VObject;
class VComponent;

/// Tipos de componente conhecidos (extensível via ComponentType custom).
enum class ComponentKind : u8
{
    Unknown = 0,
    Transform,
    Camera,
    MeshRenderer,
    Light,
    Script,
    Body, // FASE 4: corpo físico (VBody)
    Collider, // FASE 4: colisor de física (VCollider)
    Custom = 32
};

/// Base de componentes que se agregam a um VObject.
class VComponent
{
public:
    virtual ~VComponent() = default;

    [[nodiscard]] virtual ComponentKind Kind() const = 0;
    [[nodiscard]] virtual const char* KindName() const = 0;

    /// Chamado quando agregado a um objeto (owner garantido não-nulo).
    virtual void OnAttach(VObject* /*owner*/) {}
    /// Chamado antes da remoção do objeto.
    virtual void OnDetach() {}

    [[nodiscard]] VObject* Owner() const { return m_owner; }
    [[nodiscard]] bool     Enabled() const { return m_enabled; }
    void SetEnabled(bool v) { m_enabled = v; }

protected:
    VObject* m_owner   = nullptr;
    bool     m_enabled = true;
};

/// Transformação hierárquica: posição, rotação (quaternion), escala.
/// O mundo é calculado a partir do pai (composição TRS).
struct VTransform : public VComponent
{
    vc::math::Vec3 position{0.0f, 0.0f, 0.0f};
    vc::math::Quat rotation{};
    vc::math::Vec3 scale{1.0f, 1.0f, 1.0f};

    ComponentKind Kind() const override { return ComponentKind::Transform; }
    const char* KindName() const override { return "VTransform"; }

    /// Matriz local TRS.
    [[nodiscard]] vc::math::Mat4 LocalMatrix() const
    {
        return vc::math::Mat4::Compose(position, rotation, scale);
    }
};

/// Câmara perspetiva.
struct VCamera : public VComponent
{
    f32 fovYDegrees = 60.0f;
    f32 nearPlane   = 0.1f;
    f32 farPlane    = 100.0f;
    bool isActive   = false; // uma por cena (gerido por SceneManager)
    bool clearDepth = true;

    ComponentKind Kind() const override { return ComponentKind::Camera; }
    const char* KindName() const override { return "VCamera"; }

    /// Matriz de projeção (Vulkan: Y invertida implícita, profundidade 0..1).
    [[nodiscard]] vc::math::Mat4 Projection(f32 aspect) const
    {
        return vc::math::Mat4::Perspective(
            vc::math::Radians(fovYDegrees), aspect, nearPlane, farPlane);
    }
};

/// Renderizador de malha — referencia geometria por nome de recurso (marco 1).
struct VMeshRenderer : public VComponent
{
    std::string meshName;  // ex.: "cube.v3d"; vazio => nada a renderizar
    std::string materialName;

    ComponentKind Kind() const override { return ComponentKind::MeshRenderer; }
    const char* KindName() const override { return "VMeshRenderer"; }

    [[nodiscard]] bool IsRenderable() const { return !meshName.empty(); }
};

/// Luz dinâmica (5A.4). type: 0=directional, 1=point, 2=spot.
struct VLight : public VComponent
{
    u8 type = 0;                 // 0 dir / 1 point / 2 spot
    vc::math::Vec3 color{1.0f, 0.96f, 0.9f};
    f32 intensity = 1.0f;        // multiplicador (1 = padrão)
    f32 range = 10.0f;           // point/spot: alcance em unidades
    f32 innerCutoffDeg = 25.0f;  // spot: cone interno
    f32 outerCutoffDeg = 35.0f;  // spot: cone externo (fade)
    /// direção LOCAL do feixe (spot) / raios (directional, aponta na
    /// direção da luz); é rodada pelo transform do objeto no frame.
    vc::math::Vec3 localDirection{0.0f, -1.0f, 0.5f};
    bool castShadows = false;    // reservado (shadow mapping: 5A.4+)
    bool enabled = true;

    ComponentKind Kind() const override { return ComponentKind::Light; }
    const char* KindName() const override { return "VLight"; }
};

/// Corpo físico (FASE 4, bloco 2). O tipo de movimento define como o
/// corpo participa na simulação (VPhysics/Jolt no Modo Play):
///   0 = Estático — imóvel; chãos/paredes/colisores.
///   1 = Rígido   — massa, gravidade, ressalto; é empurrado e cai.
///   2 = Cinemático — empurra sem ser empurrado; ignora gravidade.
/// Sem VCollider, o corpo usa a caixa da mesh no Play (bloco 4).
struct VBody : public VComponent
{
    u8  type = 1;           // 0 estático / 1 rígido / 2 cinemático
    f32 mass = 1.0f;         // rígido: massa em kg (unidades da cena)
    f32 friction = 0.2f;     // 0 = gelo, 1 = cola (combinação geométrica)
    f32 restitution = 0.0f;  // ressalto: 0 = morto, 1 = elástico
    bool gravityOn = true;  // rígido: afectado pela gravidade?

    ComponentKind Kind() const override { return ComponentKind::Body; }
    const char* KindName() const override { return "VBody"; }
};

/// Colisor de física (FASE 4, bloco 3): a forma de colisão de um
/// objecto. Um por objecto (arquitectura um-por-tipo) — o corpo usa
/// esta forma no Play; sem VCollider o corpo usa a caixa da mesh.
/// No viewport desenha-se em ROXO (trigger = amarelo; seleccionado =
/// roxo claro e grosso); no jogo é INVISÍVEL.
struct VCollider : public VComponent
{
    /// 0 caixa / 1 esfera / 2 cápsula / 3 plano / 4 malha (só estática)
    u8 shape = 0;
    /// Caixa: meia-largura por eixo. Plano: size.x = meio-lado do
    /// quadrado (y/z ignorados). Esfera/cápsula: size.x = raio;
    /// cápsula: size.y = meia-altura da parte cilíndrica.
    vc::math::Vec3 size{0.5f, 0.5f, 0.5f};
    /// Posição LOCAL do colisor em relação ao objecto.
    vc::math::Vec3 offset{};
    /// Rotação LOCAL do colisor (graus, ordem YXZ do Quat).
    vc::math::Vec3 offsetEulerDeg{};
    /// Trigger (sensor): detecta sobreposição, NÃO bloqueia.
    bool trigger = false;
    /// Malha (shape=4): nome do asset builtin/importado ("cube" ou
    /// "Assets/Imported/xx.glb"). SÓ ESTÁTICA (o Jolt não simula malhas
    /// dinâmicas — o Play força corpo estático).
    std::string meshName = "cube";

    ComponentKind Kind() const override { return ComponentKind::Collider; }
    const char* KindName() const override { return "VCollider"; }

    /// Extensões LOCAIS (para picking/AABB — independentes da forma).
    [[nodiscard]] vc::math::Vec3 LocalExtents() const
    {
        using vc::math::Vec3;
        switch (shape)
        {
        case 1: return Vec3{size.x, size.x, size.x};            // esfera
        case 2: return Vec3{size.x, size.y + size.x, size.x};  // cápsula
        case 3: return Vec3{size.x, 0.05f, size.x};            // plano
        case 4: return Vec3{0.5f, 0.5f, 0.5f};                  // malha (provider)
        default: return size;                                   // caixa
        }
    }
};

// ------------------------------------------------------------------- VObject

/// Entidade de cena. Agrega componentes; possui identidade estável.
class VObject
{
public:
    explicit VObject(std::string name = "VObject") : m_name(std::move(name)) {}

    // identidade
    [[nodiscard]] const std::string& Name() const { return m_name; }
    void SetName(std::string n) { m_name = std::move(n); }
    [[nodiscard]] vc::ObjectId Id() const { return m_id; }

    // componentes
    /// Adiciona componente; falha se o tipo já existir (um por tipo, marco 1).
    template <typename T, typename... Args>
    T* AddComponent(Args&&... args)
    {
        static_assert(std::is_base_of_v<VComponent, T>, "T deve derivar de VComponent");
        auto comp = std::make_unique<T>(std::forward<Args>(args)...);
        if (FindComponent<T>() != nullptr) return nullptr; // um por tipo
        comp->OnAttach(this);
        T* raw = comp.get();
        m_components.push_back(std::move(comp));
        return raw;
    }

    template <typename T>
    [[nodiscard]] T* FindComponent()
    {
        for (auto& c : m_components)
            if (auto* p = dynamic_cast<T*>(c.get())) return p;
        return nullptr;
    }

    template <typename T>
    [[nodiscard]] T* GetComponent()  // versão exigente (assert)
    {
        T* p = FindComponent<T>();
        VYGO_ASSERT(p != nullptr, "componente inexistente no objeto");
        return p;
    }

    /// Remove componente do tipo T; devolve true se existia.
    template <typename T>
    bool RemoveComponent()
    {
        for (usize i = 0; i < m_components.size(); ++i)
        {
            if (dynamic_cast<T*>(m_components[i].get()) != nullptr)
            {
                m_components[i]->OnDetach();
                m_components.erase(m_components.begin() + static_cast<isize>(i));
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] usize ComponentCount() const { return m_components.size(); }

    /// B2: componentes do objeto (leitura — Inspector/activo).
    [[nodiscard]] const std::vector<std::unique_ptr<VComponent>>&
    Components() const { return m_components; }

    /// Transform garantido (criado on-demand).
    /// ETAPA 4 (bug de raiz): ligar o cache ao CRIAR — qualquer
    /// GetTransform() tardio (após AddComponent noutro sítio que não o
    /// SceneManager) deixava m_transformCache nulo => WorldMatrix()
    /// identidade => objectos câmara/luz "presos" à origem.
    [[nodiscard]] VTransform* GetTransform()
    {
        if (auto* t = FindComponent<VTransform>()) return t;
        VTransform* t = AddComponent<VTransform>();
        m_transformCache = t; // cache válido desde a criação
        return t;
    }

    // hierarquia (gerida pelo SceneManager; não mexer diretamente)
    [[nodiscard]] VObject* Parent() const { return m_parent; }
    [[nodiscard]] const std::vector<VObject*>& Children() const { return m_children; }
    [[nodiscard]] bool IsLeaf() const { return m_children.empty(); }

    /// Matriz de mundo (composição desde a raiz).
    [[nodiscard]] vc::math::Mat4 WorldMatrix() const
    {
        const vc::math::Mat4 local = m_transformCache ? m_transformCache->LocalMatrix()
                                                      : vc::math::Mat4::Identity();
        return m_parent ? m_parent->WorldMatrix() * local : local;
    }

    // estado interno (usado pelo pool/scene)
    void Internal_SetId(vc::ObjectId id) { m_id = id; }
    void Internal_BindTransform(VTransform* t) { m_transformCache = t; }
    void Internal_SetParent(VObject* p) { m_parent = p; }
    void Internal_AddChild(VObject* c) { m_children.push_back(c); }
    void Internal_RemoveChild(VObject* c)
    {
        for (usize i = 0; i < m_children.size(); ++i)
            if (m_children[i] == c)
            {
                m_children.erase(m_children.begin() + static_cast<isize>(i));
                return;
            }
    }
    /// Invalida caches de hierarquia (chamado pela cena após reparenting).
    void Internal_MarkDirty() {}

private:
    std::string m_name;
    vc::ObjectId m_id{vc::kInvalidObjectId};
    VObject*      m_parent = nullptr;
    std::vector<VObject*> m_children;
    std::vector<std::unique_ptr<VComponent>> m_components;
    VTransform*   m_transformCache = nullptr;
};

} // namespace vygo::vo
