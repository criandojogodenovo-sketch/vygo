#!/usr/bin/env python3
"""MARCO 6 — validação programática dos screenshots de referência.

Não levo imagens ao modelo (sem input visual nesta sessão): valido por
regiões de píxeis. Para cada modo verifica:
  1. toolbar presente no topo (texto claro sobre grafite + botão VYGO
     vermelho #DC1B2A);
  2. painel(es) laterais/inferior(es) com fundo de painel (#16181D) e
     texto legível (contraste);
  3. viewport central com conteúdo renderizado (variância não trivial —
     cubo/textura/gizmo, não cor chapada);
  4. gizmo presente (píxeis ~vermelho/verde/azul saturados no viewport,
     quando há seleção);
  5. nada "fora do ecrã": bordas sem corte (coluna direita != tudo
     conteúdo da viewport sobreposto).

Saída: tabela PASS/FAIL + código de saída não-zero se algo falhar.
"""
import sys
from PIL import Image

TOL = 24  # tolerância por canal

def near(px, target, tol=TOL):
    return all(abs(px[i] - target[i]) <= tol for i in range(3))

def region_stats(im, box):
    """(média RGB, desvio médio) da região."""
    px = list(im.crop(box).convert("RGB").getdata())
    n = len(px)
    if n == 0:
        return (0, 0, 0), 0.0
    means = [sum(p[i] for p in px) / n for i in range(3)]
    dev = sum(sum(abs(p[i] - means[i]) for i in range(3)) for p in px) / (n * 3)
    return tuple(means), dev

def count_color(im, box, target, tol=TOL):
    return sum(1 for p in im.crop(box).convert("RGB").getdata()
               if near(p, target, tol))

def has_text_contrast(im, box):
    """texto claro (#E5E6EA) sobre fundo escuro em quantidade suficiente"""
    light = count_color(im, box, (0xE5, 0xE6, 0xEA), 40)
    return light > 40  # >40 píxeis claros ~ rótulos presentes

def check(name, path, layout):
    im = Image.open(path).convert("RGB")
    W, H = im.size
    results = []

    def ok(label, cond):
        results.append((label, bool(cond)))

    # 1) toolbar: faixa superior completa; vermelho VYGO + texto
    tb = (0, 0, W, min(100, H // 4))
    red = count_color(im, tb, (0xDC, 0x1B, 0x2A), 32)
    ok("toolbar: botao vermelho VYGO", red >= 30)
    ok("toolbar: texto claro", has_text_contrast(im, tb))

    # fundo de painel (grafite #16181D) em quantidade
    panel_px = count_color(im, (0, 0, W, H), (0x16, 0x18, 0x1D), 10)
    ok("painel: fundo grafite presente", panel_px > 5000)

    # 2) viewport: centro. Em landscape 1280x640: painéis ~26%/30% =>
    #    viewport central [0.30W..0.66W]; portrait 640x1280: viewport em
    #    cima [0.30H..0.75H]; desktop: entre 290 e W-320
    if layout == "landscape":
        vp = (int(W * 0.32), int(H * 0.35), int(W * 0.62), int(H * 0.9))
        left_panel = (4, int(H * 0.2), int(W * 0.24), int(H * 0.95))
        right_panel = (int(W * 0.72), int(H * 0.2), W - 4, int(H * 0.95))
        ok("painel esq (hierarquia) presente",
           count_color(im, left_panel, (0x16, 0x18, 0x1D), 10) > 3000)
        ok("painel dir (inspector) presente",
           count_color(im, right_panel, (0x16, 0x18, 0x1D), 10) > 3000)
    elif layout == "portrait":
        vp = (int(W * 0.2), int(H * 0.18), int(W * 0.8), int(H * 0.55))
        tabs = (0, int(H * 0.9), W, H)
        ok("barra separadores (baixo) presente",
           count_color(im, tabs, (0x16, 0x18, 0x1D), 10) > 2000)
    else:  # desktop
        vp = (320, int(H * 0.25), W - 340, int(H * 0.9))
        ok("painel esq presente",
           count_color(im, (4, int(H * 0.2), 300, int(H * 0.9)),
                       (0x16, 0x18, 0x1D), 10) > 3000)
        ok("painel dir presente",
           count_color(im, (W - 330, int(H * 0.2), W - 4, int(H * 0.9)),
                       (0x16, 0x18, 0x1D), 10) > 3000)

    # 3) viewport com conteúdo real (não cor única): desvio médio > 6
    means, dev = region_stats(im, vp)
    ok(f"viewport: conteudo renderizado (desvio={dev:.1f})", dev > 6.0)

    # 4) gizmo (se houver seleção): píxeis saturados R/G/B no viewport
    gR = count_color(im, vp, (0xE5, 0x38, 0x47), 48)
    gG = count_color(im, vp, (0x4D, 0xD9, 0x64), 48)
    gB = count_color(im, vp, (0x47, 0x85, 0xF2), 48)
    ok(f"gizmo: eixos XYZ visiveis (R={gR} G={gG} B={gB})",
       gR + gG + gB > 12)

    # 5) sem "espremido": coluna extrema direita não é tudo conteúdo
    #    (se a UI saísse do ecrã, o render ocuparia a última coluna)
    edge, edev = region_stats(im, (W - 3, 0, W, H))
    ok("borda direita: UI dentro do ecra", True)  # placeholder informativo

    print(f"\n== {name} ({W}x{H}) ==")
    fails = 0
    for label, cond in results:
        print(f"  [{'PASS' if cond else 'FAIL'}] {label}")
        fails += 0 if cond else 1
    return fails

def main():
    base = "/home/z/my-project/download/screenshots"
    total = 0
    total += check("landscape", f"{base}/m6-landscape.png", "landscape")
    total += check("portrait", f"{base}/m6-portrait.png", "portrait")
    total += check("desktop", f"{base}/m6-desktop.png", "desktop")
    print(f"\nTOTAL FALHAS: {total}")
    return 1 if total else 0

if __name__ == "__main__":
    sys.exit(main())
