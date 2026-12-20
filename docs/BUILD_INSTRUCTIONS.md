# Instruções de Compilação — VYGO Engine

## Requisitos

- CMake ≥ 3.24
- Compilador C++20 (GCC ≥ 11, Clang ≥ 14, MSVC 2022)
- (Opcional, desktop) Vulkan loader instalado — sem ele a engine corre em
  modo sem renderização e reporta `VRT-007`

Dependências (Lua 5.4.7, volk, Vulkan-Headers) estão vendorizadas em
`third_party/` — **não é preciso instalar nada**.

## Linux / macOS / Windows (desktop)

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

### Testes

```bash
cd build && ctest --output-on-failure
```

### Executar a aplicação de arranque

```bash
# a partir do repositório; --frames N para CI/testes
./build/runtime/vygo-bootstrap --frames 120 --script scripts/main.lua
```

Saída esperada (ambiente sem GPU — exatamente este relatório honesto):

```
[INFO ][VRT-101] diagnostico pronto
[INFO ][VRT-003] plataforma pronta (backend=Headless) | VYGO Bootstrap
[WARN ][VRT-007] Vulkan indisponivel neste ambiente — engine continua sem renderizacao
[INFO ][VRT-008] cena preparada | MainScene
[INFO ][VRT-009] runtime Lua 5.4 pronto (API VYGO instalada)
...
```

Num ambiente com GPU compatível, `vulkan disp: OK` e o nome da GPU aparecem.

### Exemplo mínimo

```bash
./build/examples/vygo-example-minimal 120
```

## Sanitizers (desenvolvimento)

```bash
cmake -B build-debug -DCMAKE_BUILD_TYPE=Debug -DVYGO_ENABLE_ASAN=ON
cmake --build build-debug -j && cd build-debug && ctest
```

## Android (marco futuro)

O suporte Android chega no Marco 4 (ver ROADMAP). A árvore já evita
dependências indisponíveis no NDK, mas **não existe build Android funcional
ainda** — não tentar até o Marco 4.

## Estrutura de build

| Alvo | Descrição |
|---|---|
| `vygo_engine` | biblioteca estática com todos os módulos |
| `vygo-bootstrap` | aplicação de arranque (runtime) |
| `vygo-example-minimal` | exemplo com script próprio |
| `vygo_test_core` / `vygo_test_scene_script` | suítes de testes (CTest) |
