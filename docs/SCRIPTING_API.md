# Especificação Oficial da API de Scripting VYGO

> **Regra absoluta**: a VYGO usa Lua 5.4 sem modificações. Não existem
> palavras-chave, operadores ou construções sintáticas próprias — toda a
> personalização vive nesta API implementada em C++.
>
> Este documento é a **fonte única de verdade** da API: nenhuma função é
> implementada sem constar aqui, e nenhuma função aqui listada fica sem
> implementação real.

## Princípios

1. **Lua 5.4 puro** — qualquer script VYGO corre num interpretador Lua 5.4
   padrão (as funções VYGO.* é que não existirão lá).
2. **Sem exposição de C++** — scripts nunca manipulam ponteiros ou estruturas
   internas; objetos são referenciados por **id inteiro** (u64 packed).
3. **Erros nunca derrubam a engine** — erro de script é reportado
   (VSR-100), contado, e o script desativa-se após 3 erros (circuit breaker).
4. **Nomes com significado** — nada de `GetObject`/`CreateObject` genéricos;
   cada função diz o que faz.

## Ciclo de vida de um script

```lua
function VYGO_Start()          -- uma vez, quando o script arranca
end

function VYGO_Update(deltaTime) -- por frame (deltaTime em segundos)
end

function VYGO_OnCollision(otherName) -- reservado: física (marco futuro)
end

function VYGO_OnDestroy()       -- quando o script/objeto é removido
end
```

Todas as funções são **opcionais**. `deltaTime` é `number` (float).

## Módulo `VYGO.Objects`

Operações sobre objetos da cena. O `id` é o inteiro devolvido por `Create`/`Find`.

| Função | Parâmetros | Retorno | Erros |
|---|---|---|---|
| `VYGO.Objects.Create(name)` | `name: string` (opcional, padrão `"VObject"`) | `id: integer` ou `nil, msg: string` | cena indisponível |
| `VYGO.Objects.Find(name)` | `name: string` | `id: integer` ou `nil` | — |
| `VYGO.Objects.Destroy(id)` | `id: integer` | `true` ou `false, msg` | id inválido/reciclado |
| `VYGO.Objects.SetPosition(id, x, y, z)` | `id, x, y, z: number` | — | levanta erro Lua se id inválido |
| `VYGO.Objects.GetPosition(id)` | `id: integer` | `x, y, z: number` (3 valores) | idem |
| `VYGO.Objects.Translate(id, dx, dy, dz)` | `id, dx, dy, dz: number` | — | idem |
| `VYGO.Objects.Rotate(id, ex, ey, ez)` | `id, e*: number` (graus, euler) | — | idem |
| `VYGO.Objects.SetScale(id, s)` ou `(id, sx, sy, sz)` | `number[, number, number]` | — | idem |
| `VYGO.Objects.SetName(id, name)` | `id: integer, name: string` | — | idem |

**Semântica de erro**: `Create`/`Find`/`Destroy` devolvem `nil`/`false` +
mensagem (padrão Lua "respectful"); as funções de transformação **levanta**
erro Lua (`luaL_error`) porque operar sobre um id morto é bug do script.

## Módulo `VYGO.Scene`

| Função | Parâmetros | Retorno | Notas |
|---|---|---|---|
| `VYGO.Scene.SetMainCamera(objectName)` | `objectName: string` | `true` ou `false, msg` | o objeto precisa de componente câmara |
| `VYGO.Scene.ObjectCount()` | — | `integer` | — |
| `VYGO.Scene.Name()` | — | `string` | nome da cena ativa |
| `VYGO.Scene.Loaded()` | — | `boolean` | — |

## Módulo `VYGO.Diagnostics`

| Função | Parâmetros | Retorno | Para onde vai |
|---|---|---|---|
| `VYGO.Diagnostics.Info(msg)` | `msg: string` | — | registo `VGM-001` (Info) |
| `VYGO.Diagnostics.Warning(msg)` | `msg: string` | — | registo `VGM-002` (Warning) |
| `VYGO.Diagnostics.Error(msg)` | `msg: string` | — | registo `VGM-003` (Error) |

Mensagens aparecem na consola e no ring buffer (futura consola do editor).

## Módulo `VYGO.Time`

| Função | Parâmetros | Retorno |
|---|---|---|
| `VYGO.Time.Delta()` | — | `number` — delta do último frame (s) |
| `VYGO.Time.Elapsed()` | — | `number` — tempo desde o arranque (s) |

## Regras de acesso

- IDs são opacos: não fazer aritmética; guardar o valor devolvido.
- Um id reciclado (objeto destruído e slot reutilizado) **não** resolve para
  o objeto novo — a geração embutida no id invalida-o.
- Scripts de cena carregam com owner inválido (operam na cena);
  scripts de objeto (associação por objeto no editor) chegam com o marco do
  editor.

## Exemplo completo

```lua
local spinner -- id do objeto criado no Start

function VYGO_Start()
    VYGO.Scene.SetMainCamera("MainCamera")
    spinner = VYGO.Objects.Create("Spinner")
    if spinner then
        VYGO.Objects.SetPosition(spinner, 0, 1, 0)
    end
end

function VYGO_Update(dt)
    if spinner then
        VYGO.Objects.Rotate(spinner, 0, 90 * dt, 0)
    end
end
```

## Módulo `VYGO.Input` (5A.5 — implementado)

Estado instantâneo de input (teclado + rato/toque). As funções devolvem
valores do frame corrente; scripts só acedem via env próprio (sandbox).

```lua
VYGO.Input.KeyDown("Space")      -- true enquanto a tecla está baixa
VYGO.Input.KeyPressed("Space")   -- true só no frame em que baixou
VYGO.Input.KeyReleased("Space")  -- true só no frame em que subiu
VYGO.Input.MouseDown(0)          -- botão do rato (0=esq, 1=dir, 2=meio)
VYGO.Input.MouseX() / MouseY()   -- posição (pixels; DPI aplicado)
VYGO.Input.TouchCount()          -- nº de dedos no ecrã (Android)
VYGO.Input.TouchX(i) / TouchY(i) -- posição do dedo i (0..TouchCount()-1)
```

Notas: nomes de teclas seguem SDL (`"A"`, `"Space"`, `"Left"`, `"F1"`);
`MouseDown` aceita índice 0-2. No Android, `TouchCount>0` reporta toques.

## Sandbox (5A.5 — implementado)

Cada script corre com **ambiente próprio**: `VYGO`, funções `VYGO_*` e um
subconjunto seguro da biblioteca padrão (string/table/math — sem `io`,
`os.execute`, `load`, `debug`). Um script não vê globals de outros
scripts nem o `VYGO` de outro. Limites por chamada (proteção de loops
infinitos): instruções máximas por callback; exceder desativa o script
até `ResetScript` (circuit breaker por erros já existente).

## Roadmap da API (não implementado — não usar)

`VYGO.Physics.*`, `VYGO.Audio.*`, `VYGO.Animation.*`,
`VYGO.Events.*` (comunicação entre objetos), `VYGO.Collisions.*`.
Estes módulos serão adicionados a este documento **antes** da implementação.
