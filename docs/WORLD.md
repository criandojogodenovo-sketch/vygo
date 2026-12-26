# Mundo e grelha (bloco 9 do PR #4)

## Grelha "infinita"

`MakeGridInfinite(cx, cz, radius)` (Geometry.cpp) constrói a grelha POR
FRAME centrada no ALVO da câmara (snap a 1 unidade — a grelha nunca
"escorrega"). Linhas de 1 em 1; principais a cada 10 (mais vivas); as
cores desvanecem quadraticamente para o fundo do editor porque o
pipeline de linhas não tem blending. O raio adapta-se à distância da
câmara (mín. 60, máx. 600 unidades) — parece infinita sem linhas a
"terminar" (antes: `MakeGrid(10)` fixo de 20×20 na origem).

## Câmara

- `far = 10000` (era 200 no editor e 100 no VCamera por omissão de cena
  nova; cenas antigas gravadas mantêm o far que têm).
- Zoom (`ClampDistance`) até **5000** unidades (era 500).
- Pan e zoom são proporcionais à distância: o pan escala com
  `m_distance` e o zoom é multiplicativo — mantém-se com o mundo grande.
- Near DINÂMICO: ~1% da distância (clamp 0.05..2) — com far=10000, um
  near fixo de 0.1 gastava a profundidade nos primeiros metros e causava
  z-fighting longe. Cenas/jogo podem impor near fixo com `SetClipping`.
- SEM limites artificiais de posição: o inspector aceita ±3.4e38 (o
  float é o limite real).

## Precisão em unidades float32 (teste a 5000 u)

O teste `f1_b9_camara_mundo_grande` coloca um objecto a 5000 unidades e
verifica o round-trip do `.vscene`. Limites documentados do float32:

| Distância | Resolução (2^-23 × valor) |
|---|---|
| 1 | ~0.0000001 |
| 1000 | ~0.00012 |
| 5000 | ~0.0006 |
| 10000 | ~0.0012 |
| 100000 | ~0.006 |

Consequências práticas: abaixo de ~10000 unidades a precisão é
sub-milimétrica (adequada); acima de ~100000 (e perto de 1.7M, onde o
float satura a granularidade de 1/8) a recomendação é origem flutuante
(trasladar o mundo para perto da câmara) — fora do âmbito deste bloco.
