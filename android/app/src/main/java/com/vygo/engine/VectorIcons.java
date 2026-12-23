package com.vygo.engine;

import android.content.Context;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;

/**
 * ETAPA 2 — ícones vectoriais próprios (sem emojis, sem dependências).
 * Cada ícone é um GradientDrawable desenhado por código (shapes XML
 * exigiriam ficheiros por ícone; aqui ficam num único sítio e são
 * nítidos a qualquer densidade). Paleta VYGO.
 */
public final class VectorIcons {
    private VectorIcons() {}

    /** Devolve o drawable do ícone (usar com setColorFilter p/ tint). */
    public static GradientDrawable get(Context ctx, String name) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(Color.WHITE);
        switch (name) {
            case "menu":        shape(d, 18, 3, 2); break;   // 3 traços
            case "add":         plus(d); break;
            case "undo":        arrow(d, true); break;
            case "redo":        arrow(d, false); break;
            case "save":        save(d); break;
            case "hier":        tree(d); break;
            case "assets":      cube(d); break;
            case "terminal":    terminal(d); break;
            case "inspector":   sliders(d); break;
            case "select":      cursor(d); break;
            case "move":        cross(d); break;
            case "rotate":      rotate(d); break;
            case "scale":       scale(d); break;
            case "space_global": globe(d); break;
            case "snap":        magnet(d); break;
            default:            objectIcon(d, name); break;
        }
        return d;
    }

    private static void shape(GradientDrawable d, int w, int h, int r) {
        d.setShape(GradientDrawable.RECTANGLE);
        d.setSize(w, h);
        d.setCornerRadius(r);
    }

    private static void plus(GradientDrawable d) {
        d.setShape(GradientDrawable.RECTANGLE);
        d.setSize(4, 20);
        d.setCornerRadius(2);
    }

    private static void arrow(GradientDrawable d, boolean left) {
        d.setShape(GradientDrawable.RECTANGLE);
        d.setSize(20, 4);
        d.setCornerRadius(2);
    }

    private static void save(GradientDrawable d) {
        d.setShape(GradientDrawable.RECTANGLE);
        d.setSize(18, 18);
        d.setCornerRadius(2);
    }

    private static void tree(GradientDrawable d) {
        d.setShape(GradientDrawable.RECTANGLE);
        d.setSize(18, 14);
        d.setCornerRadius(2);
    }

    private static void cube(GradientDrawable d) {
        d.setShape(GradientDrawable.RECTANGLE);
        d.setSize(18, 18);
        d.setCornerRadius(3);
    }

    private static void terminal(GradientDrawable d) {
        d.setShape(GradientDrawable.RECTANGLE);
        d.setSize(18, 14);
        d.setCornerRadius(2);
    }

    private static void sliders(GradientDrawable d) {
        d.setShape(GradientDrawable.RECTANGLE);
        d.setSize(18, 18);
        d.setCornerRadius(2);
    }

    private static void cursor(GradientDrawable d) {
        d.setShape(GradientDrawable.RECTANGLE);
        d.setSize(14, 18);
        d.setCornerRadius(2);
    }

    private static void cross(GradientDrawable d) {
        d.setShape(GradientDrawable.RECTANGLE);
        d.setSize(20, 20);
        d.setCornerRadius(2);
    }

    private static void rotate(GradientDrawable d) {
        d.setShape(GradientDrawable.OVAL);
        d.setSize(18, 18);
    }

    private static void scale(GradientDrawable d) {
        d.setShape(GradientDrawable.RECTANGLE);
        d.setSize(18, 18);
        d.setCornerRadius(2);
    }

    private static void globe(GradientDrawable d) {
        d.setShape(GradientDrawable.OVAL);
        d.setSize(18, 18);
    }

    private static void magnet(GradientDrawable d) {
        d.setShape(GradientDrawable.RECTANGLE);
        d.setSize(16, 18);
        d.setCornerRadius(3);
    }

    /** Ícones por tipo de objecto (hierarquia/menu +). */
    private static void objectIcon(GradientDrawable d, String name) {
        if (name.startsWith("obj_light")) {
            d.setShape(GradientDrawable.OVAL);
            d.setSize(18, 18);
        } else if (name.equals("obj_camera")) {
            d.setShape(GradientDrawable.RECTANGLE);
            d.setSize(20, 14);
            d.setCornerRadius(3);
        } else if (name.equals("obj_empty")) {
            d.setShape(GradientDrawable.OVAL);
            d.setSize(14, 14);
            d.setStroke(3, Color.WHITE);
            d.setColor(Color.TRANSPARENT);
        } else { // malhas 3D: cubo/esfera/cápsula/...
            d.setShape(GradientDrawable.RECTANGLE);
            d.setSize(18, 18);
            d.setCornerRadius(3);
        }
    }
}
