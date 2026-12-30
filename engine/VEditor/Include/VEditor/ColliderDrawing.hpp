// VYGO Engine — VEditor/ColliderDrawing.hpp
// FASE 4 (bloco 3): wireframes dos V-Collisions no viewport.
//
// Regras visuais (requisito FASE 4):
//   - colisor normal: ROXO, linhas comuns (2px, com depth test);
//   - colisor do objecto SELECIONADO: roxo CLARO e GROSSO (overlay 3px,
//     sempre visível por cima da geometria);
//   - trigger (não seleccionado): AMARELO;
//   - botão "Colisores" esconde/mostra tudo (EditorState::showColliders);
//   - no MODO JOGO são INVISÍVES (o Play não desenha colisores).
//
// Escala: caixa/plano/malha seguem a escala DO OBJECTO por eixo; esfera
// e cápsula usam escala UNIFORME (o maior eixo — o Jolt não deforma
// formas convexas anisotropicamente). O MESMO ajuste é feito no Play
// (bloco 4), logo o wireframe é WYSIWYG.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Math.hpp"

namespace vygo::vr { class GizmoLayer; }
namespace vygo::vo { class VObject; struct VCollider; }

namespace vygo::ved
{

/// Cor do colisor conforme estado (seleccionado > trigger > normal).
[[nodiscard]] vc::math::Vec3 ColliderColor(bool selected, bool trigger);

/// Meia-largura LOCAL de uma malha (builtin 0.5; provider do asset
/// quando ligado — ver Editor::SetMeshHalfExtentsProvider).
using MeshExtentsFn = vc::math::Vec3 (*)(void* user,
                                         const std::string& meshName);

/// Constrói as linhas wireframe de um colisor nas camadas do renderer.
/// normal: linhas comuns (2px); selectedLayer: overlay grosso (3px).
/// O colisor vai para selectedLayer SÓ quando o objecto está
/// seleccionado (raio claro e grosso por cima de tudo).
void BuildColliderWire(const vo::VObject& obj, const vo::VCollider& col,
                       bool selected, vr::GizmoLayer* normal,
                       vr::GizmoLayer* selectedLayer,
                       void* meshExtUser, MeshExtentsFn meshExtFn);

} // namespace vygo::ved

#include <string>
