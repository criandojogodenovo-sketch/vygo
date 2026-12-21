# Formato de Projeto e Cena VYGO

> `.vscene` e `project.vygo` — texto legível, versionado, validado.

## Por que texto (não binário)

- Diffs revisáveis em git (controle de versão do jogo).
- Debugável com qualquer editor; sem ferramentas proprietárias.
- Corrupção detetável e mensagens de erro úteis.

Formato: **JSON** (nlohmann/json 3.11.3, MIT — ADR-0009).

## Estrutura de um projeto

```
MeuJogo/
 ├── project.vygo          manifesto (JSON)
 ├── Scenes/
 │    └── Main.vscene      cena(s) — texto JSON
 ├── Scripts/              Lua 5.4
 ├── Assets/
 │    ├── Models/          (futuro: .v3d / GLTF)
 │    ├── Textures/
 │    └── Materials/
 └── Settings/
```

### project.vygo (v1)

```json
{
  "vygo_project": true,
  "version": 1,
  "name": "MeuJogo",
  "activeScene": "Main",
  "scenes": [
    { "name": "Main", "path": "Scenes/Main.vscene" }
  ]
}
```

- `vygo_project`: marcador de validação (rejeita ficheiros não-VYGO).
- `version`: versão do formato (a build suporta ≤ suportada; acima =
  erro claro). Atual: **1**.
- Cenas registadas são validadas na abertura (existência + parse).

## Formato .vscene (v1)

```json
{
  "vygo_scene": true,
  "version": 1,
  "name": "MainScene",
  "objects": [
    {
      "id": 8589934594,
      "name": "Cubo",
      "parent": null,
      "components": [
        {
          "type": "VTransform",
          "position": [0.0, 0.5, 0.0],
          "rotationQuat": [0.0, 0.0, 0.0, 1.0],
          "scale": [1.2, 1.2, 1.2]
        },
        {
          "type": "VMeshRenderer",
          "mesh": "cube",
          "material": "",
          "enabled": true
        },
        {
          "type": "VCamera",
          "fov": 60.0,
          "near": 0.1,
          "far": 100.0
        }
      ]
    }
  ],
  "activeCamera": 8589934596
}
```

### Semântica

| Campo | Descrição |
|---|---|
| `id` | ObjectId empacotado (u64: geração<<32 \| índice). **Estável dentro do ficheiro** — usado para `parent`/`activeCamera`. Novos IDs são gerados no load (o ficheiro é fonte de verdade das relações, não dos handles runtime). |
| `parent` | `id` do pai ou `null` (raiz). Deve referenciar objeto **presente no ficheiro**. |
| `rotationQuat` | Quaternion XYZW (a rotação canónica da engine). |
| `activeCamera` | `id` do objeto com a câmara ativa, ou `null`. |
| `components[].type` | Nome canónico (`VTransform`, `VMeshRenderer`, `VCamera`). **Tipos desconhecidos são ignorados** (compatibilidade futura: abrir um projeto de versão futura não destrói dados novos). |

### Regras de validação (Load)

1. JSON sintaticamente válido (erro com posição do byte).
2. Marcador `vygo_scene: true` e `version` ≤ suportada.
3. `objects` é array; cada item tem `id` e `name`.
4. **Sem IDs duplicados** (erro explícito).
5. `parent` referencia objeto existente no ficheiro.
6. Hierarquia aplicada via `SceneManager::SetParent` — **ciclos
   rejeitados** pela cena (erro "ciclo na hierarquia").
7. Componentes: campos numéricos validados (tamanhos de array); tipos
   desconhecidos ignorados silenciosamente (futuro).

Em qualquer falha, a cena destino **não fica corrompida** (o load
falha antes de mutações parciais visíveis; `Clear()` só corre após
validação básica).

### Gravação segura

`SceneSerializer::Save`: serializa → escreve `caminho.tmp` →
`rename()` POSIX (atómico). Uma interrupção nunca deixa meio ficheiro
no destino (fica o `.tmp`, descartável).

### Assets nas cenas (M4)

`VMeshRenderer.meshName` guarda o **caminho do asset no projeto**
(ex.: `"Assets/Imported/duas_caixas.glb"`). No load, o AssetManager
reimporta (cache por caminho) e o renderer faz upload uma vez —
a cena volta com o modelo completo (testado: 5 objetos → reabertura).

## Extensões futuras (reservado)

- v2: materiais por referência (`Assets/Materials/*.vmat`), meshes
  externas (`Assets/Models/*.v3d`), scripts por objeto
  (`Scripts/*.lua`), prefabs.
- O campo `version` + componentes ignorados garantem que builds antigas
  abrem projetos novas com perda mínima e mensagem clara.
