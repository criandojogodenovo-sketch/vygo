package com.vygo.engine;

import android.content.Context;
import android.graphics.drawable.Drawable;

/**
 * ETAPA 2 — ícones vectoriais próprios (sem emojis, sem dependências).
 * FIX 1 (teste em telemóvel): antes eram GradientDrawable desenhados por
 * código (só rectângulos/ovais — no ecrã liam-se como quadrados
 * cinzentos). Agora são VectorDrawables XML REAIS (res/drawable/ic_*.xml,
 * 24dp com paths), nítidos a qualquer densidade e reconhecíveis.
 */
public final class VectorIcons {
    private VectorIcons() {}

    /** Devolve o drawable do ícone (usar com setColorFilter p/ tint). */
    public static Drawable get(Context ctx, String name) {
        int id = resId(ctx, name);
        if (id == 0) id = resId(ctx, "obj_empty"); // fallback seguro
        Drawable d = ctx.getDrawable(id);
        if (d == null) // último recurso (nunca em build normal)
            d = ctx.getDrawable(resId(ctx, "obj_empty"));
        return d;
    }

    private static int resId(Context ctx, String name) {
        return ctx.getResources().getIdentifier(
                "ic_" + name, "drawable", ctx.getPackageName());
    }
}
