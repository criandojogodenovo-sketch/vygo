package com.vygo.engine;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.text.InputType;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.inputmethod.EditorInfo;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.PopupMenu;
import android.widget.PopupWindow;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * ETAPA 2 — INTERFACE ANDROID NATIVA (Android Views) por cima da
 * viewport Vulkan do SDL. Sem Dear ImGui. Tema escuro VYGO:
 * fundo #15171B, painéis #1E2127, destaque #C93434. Base de desenho
 * 800x360dp (adaptável); alvos de toque >= 48dp; só landscape.
 *
 * Os botões chamam EditorJni (camada de comandos partilhada); a
 * hierarquia/inspector/terminal fazem poll do snapshot nativo. Os
 * toques nos painéis NÃO chegam à viewport: os painéis consomem os
 * seus eventos (clickable); a área central deixa passar para o
 * SDLSurface (gestos nativos do SDL).
 */
public final class EditorUi {

    // ---- paleta (constantes do enunciado) ----
    public static final int COL_BG       = Color.parseColor("#15171B");
    public static final int COL_PANEL    = Color.parseColor("#1E2127");
    public static final int COL_PANEL_HI = Color.parseColor("#262932");
    public static final int COL_ACCENT   = Color.parseColor("#C93434");
    public static final int COL_TEXT     = Color.parseColor("#E5E7EB");
    public static final int COL_TEXT_DIM = Color.parseColor("#8B90A0");

    private static final int TOP_BAR_DP = 48;
    private static final int LEFT_BAR_DP = 56;
    private static final int TOOL_BTN_DP = 48;

    private final Activity activity;
    private final Callbacks cb;
    private final float density;

    // disposição persistida
    private boolean hierOpen = true;
    private boolean inspOpen = true;
    // FIX 7: default 110dp — MENOS de metade (era 140 e a folha com a
    // linha de abas em peso igual ocupava >metade e escondia a viewport)
    private int bottomSheetDp = 110;   // altura da folha inferior
    private int bottomTab = -1;        // -1 fechado; 0 terminal; 1 assets
    private int termFilter = 0;        // 0 tudo; 1 avisos+; 2 erros+

    // views principais
    private LinearLayout root;
    private LinearLayout hierPanel, inspPanel, bottomSheet;
    // FASE 4 (bloco 4): modo play — topbar/barras laterais escondem-se
    // (ecrã inteiro na MESMA janela, sem nova Activity) e um overlay
    // discreto (pausar/parar/terminal) fica por cima da viewport.
    private LinearLayout topBar;
    private ScrollView leftScroll;
    private LinearLayout playBar;
    private int playBtnPauseId, playBtnStopId, playBtnTermId;
    private int playMode = 0; // 0 parado / 1 a jogar / 2 pausado (poll)
    private TextView dirtyMark, countLabel;
    private Button btnUndo, btnRedo;
    private LinearLayout hierList, inspContent, terminalList, assetsList;
    private ScrollView termScroller;
    private final int[] toolButtonIds = new int[4];
    private int spaceBtnId, snapBtnId;

    /** Eventos que a UI pede à Activity (SAF, projectos). */
    public interface Callbacks {
        void onImportGlb();
        void onNewProject();
        void onOpenProject();
        /** P2: gravar o projecto corrente na pasta SAF escolhida. */
        void onSaveToSaf();
        void onProjectsFolder();
        /** B4: ecrã de definições (projecto, grelha, snap, câmara). */
        void onSettings();
    }

    public EditorUi(Activity activity, Callbacks cb) {
        this.activity = activity;
        this.cb = cb;
        this.density = activity.getResources().getDisplayMetrics().density;
        loadLayout();
    }

    private int dp(float v) { return Math.round(v * density); }

    // ============================================================ construção

    /** Constrói e devolve a view raiz da UI (por cima da viewport). */
    public View build() {
        root = new LinearLayout(activity);
        root.setOrientation(LinearLayout.VERTICAL);

        // barra de topo (48dp, largura total)
        topBar = buildTopBar();

        // linha do meio: [esquerda][hierarquia][viewport][inspector]
        LinearLayout midRow = new LinearLayout(activity);
        midRow.setOrientation(LinearLayout.HORIZONTAL);

        // P6: barra lateral com SCROLL real — os botões têm ALTURA FIXA
        // (54dp) dentro do ScrollView; com peso (layout weight) eles
        // encolhiam para caber e o ScrollView nunca scrollava.
        leftScroll = new ScrollView(activity);
        leftScroll.setBackgroundColor(COL_PANEL);
        leftScroll.setFillViewport(true);
        LinearLayout leftBar = buildLeftBar();
        leftScroll.addView(leftBar, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        midRow.addView(leftScroll, new LinearLayout.LayoutParams(
                dp(LEFT_BAR_DP), ViewGroup.LayoutParams.MATCH_PARENT));

        hierPanel = buildHierarchyPanel();
        midRow.addView(hierPanel, new LinearLayout.LayoutParams(
                hierOpen ? dp(180) : 0, ViewGroup.LayoutParams.MATCH_PARENT));

        FrameLayout center = new FrameLayout(activity);
        center.addView(buildViewportOverlay(), new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
        midRow.addView(center, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.MATCH_PARENT, 1f));

        inspPanel = buildInspectorPanel();
        midRow.addView(inspPanel, new LinearLayout.LayoutParams(
                inspOpen ? dp(232) : 0, ViewGroup.LayoutParams.MATCH_PARENT));

        // coluna central vertical: meios + folha inferior
        LinearLayout centerCol = new LinearLayout(activity);
        centerCol.setOrientation(LinearLayout.VERTICAL);
        centerCol.addView(midRow, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        bottomSheet = buildBottomSheet();
        centerCol.addView(bottomSheet, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                bottomTab >= 0 ? dp(bottomSheetDp) : 0));

        root.addView(topBar, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(TOP_BAR_DP)));
        root.addView(centerCol, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        // P3: rect inicial + reacção a rotações/resize (o primeiro
        // applyPanelSizes pode correr antes do layout ter dimensões)
        root.getViewTreeObserver().addOnGlobalLayoutListener(
                this::pushViewportRect);

        return root;
    }

    // ---------------------------------------------------------------- topo

    private LinearLayout buildTopBar() {
        LinearLayout bar = panel(LinearLayout.HORIZONTAL);
        bar.setPadding(dp(4), 0, dp(4), 0);

        // menu (ícone vectorial próprio)
        bar.addView(iconButton("menu", v -> showMainMenu(v)),
                sized(dp(44), ViewGroup.LayoutParams.MATCH_PARENT));

        // FIX 5: nome REAL do projecto e da cena (vem do snapshot JNI)
        LinearLayout titleBox = new LinearLayout(activity);
        titleBox.setOrientation(LinearLayout.VERTICAL);
        titleBox.setGravity(Gravity.CENTER_VERTICAL);
        projectLabel = textView("— / —", 13, COL_TEXT);
        projectLabel.setMaxLines(1);
        dirtyMark = textView("", 11, COL_ACCENT);
        titleBox.addView(projectLabel);
        titleBox.addView(dirtyMark);
        bar.addView(titleBox, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.MATCH_PARENT, 1f));

        // FIX 1/FIX 4: botões com ícone + nome curto; "Refazer" inteiro
        // numa linha (setSingleLine + paddings justos; 56dp era pouco)
        btnUndo = iconTextButton("undo", "Anular", () -> EditorJni.undo());
        btnRedo = iconTextButton("redo", "Refazer", () -> EditorJni.redo());
        bar.addView(btnUndo, sized(dp(74), ViewGroup.LayoutParams.MATCH_PARENT));
        bar.addView(btnRedo, sized(dp(80), ViewGroup.LayoutParams.MATCH_PARENT));
        bar.addView(iconTextButton("save", "Guardar", () -> {
            EditorJni.save();
            toast("Cena gravada");
        }), sized(dp(86), ViewGroup.LayoutParams.MATCH_PARENT));

        // P6: toggles de painel com ESTADO VISÍVEL (ativo = acento
        // vermelho; era o "ícone cinzento" — ficava sempre apagado) e
        // SÓ UM PAINEL GRANDE DE CADA VEZ (hierarquia XOR inspector:
        // ambos abertos comiam 412dp dos 800dp do ecrã base).
        ImageView hierBtn = iconToggleButton("hier", b -> {
            hierOpen = !hierOpen;
            if (hierOpen) inspOpen = false; // P6: um painel grande
            applyPanelSizes();
            saveLayout();
        });
        hierBtn.setId(View.generateViewId());
        hierBtnId = hierBtn.getId();
        bar.addView(hierBtn, sized(dp(46), ViewGroup.LayoutParams.MATCH_PARENT));
        ImageView assetsBtn = iconToggleButton("assets", b -> setBottomTab(1, true));
        assetsBtn.setId(View.generateViewId());
        assetsBtnId = assetsBtn.getId();
        bar.addView(assetsBtn, sized(dp(46), ViewGroup.LayoutParams.MATCH_PARENT));
        ImageView termBtn = iconToggleButton("terminal", b -> setBottomTab(0, true));
        termBtn.setId(View.generateViewId());
        termBtnId = termBtn.getId();
        bar.addView(termBtn, sized(dp(46), ViewGroup.LayoutParams.MATCH_PARENT));
        ImageView inspBtn = iconToggleButton("inspector", b -> {
            inspOpen = !inspOpen;
            if (inspOpen) hierOpen = false; // P6: um painel grande
            applyPanelSizes();
            saveLayout();
        });
        inspBtn.setId(View.generateViewId());
        inspBtnId = inspBtn.getId();
        bar.addView(inspBtn, sized(dp(46), ViewGroup.LayoutParams.MATCH_PARENT));
        // FASE 4 (bloco 3): mostrar/esconder os wireframes dos colisores
        // (roxo normal / amarelo trigger / roxo claro+grosso seleccionado)
        ImageView colBtn = iconToggleButton("colliders", b -> {
            collidersOn = !collidersOn;
            EditorJni.setCollidersVisible(collidersOn);
            highlightIconButton(b.getId(), collidersOn);
        });
        colBtn.setId(View.generateViewId());
        collidersBtnId = colBtn.getId();
        bar.addView(colBtn, sized(dp(46), ViewGroup.LayoutParams.MATCH_PARENT));
        // FASE 4 (bloco 4): JOGAR — ecrã inteiro pela câmara da cena
        // (mesma janela, sem nova Activity; o Play/Pausa/Parar passam
        // para o overlay do play)
        ImageView playBtn = iconToggleButton("play", b -> EditorJni.play());
        playBtn.setColorFilter(COL_ACCENT); // ação principal em destaque
        bar.addView(playBtn, sized(dp(46), ViewGroup.LayoutParams.MATCH_PARENT));
        return bar;
    }

    private TextView projectLabel;
    private int hierBtnId, inspBtnId, assetsBtnId, termBtnId;
    private int collidersBtnId; // FASE 4 (bloco 3)
    /** Estado vindo do núcleo (poll): colisores visíveis? */
    private boolean collidersOn = true;

    /** P6: estado dos toggles da topbar (ativo = acento + fundo). */
    private void updateToggleStates() {
        highlightIconButton(hierBtnId, hierOpen);
        highlightIconButton(inspBtnId, inspOpen);
        highlightIconButton(assetsBtnId, bottomTab == 1);
        highlightIconButton(termBtnId, bottomTab == 0);
        highlightIconButton(collidersBtnId, collidersOn); // FASE 4
    }

    private void highlightIconButton(int viewId, boolean active) {
        if (root == null) return;
        View v = root.findViewById(viewId);
        if (v instanceof ImageView)
        {
            ((ImageView) v).setColorFilter(active ? COL_ACCENT : COL_TEXT_DIM);
            v.setBackgroundColor(active ? COL_PANEL_HI : Color.TRANSPARENT);
        }
    }

    private void showMainMenu(View anchor) {
        PopupMenu pm = new PopupMenu(activity, anchor);
        pm.getMenu().add("Novo projecto");
        pm.getMenu().add("Abrir projecto");
        pm.getMenu().add("Gravar na pasta (SAF)");
        pm.getMenu().add("Pasta de projectos");
        pm.getMenu().add("Definições");
        pm.getMenu().add("Repor disposição");
        pm.setOnMenuItemClickListener(item -> {
            String t = String.valueOf(item.getTitle());
            if (t.startsWith("Novo")) cb.onNewProject();
            else if (t.startsWith("Abrir")) cb.onOpenProject();
            else if (t.startsWith("Gravar")) cb.onSaveToSaf();
            else if (t.startsWith("Pasta")) cb.onProjectsFolder();
            else if (t.startsWith("Definições")) showSettings();
            else if (t.startsWith("Repor")) resetLayout();
            return true;
        });
        pm.show();
    }

    private void showSnapDialog(View anchor) {
        // B4: o snap migrou para o ecrã de DEFINIÇÕES (showSettings);
        // o toque longo no botão Snap abre lá a secção respectiva.
        showSettings();
    }

    // ------------------------------------------------ B4: ecrã definições

    private PopupWindow settingsWin;

    /** Ecrã de definições: projecto, grelha, snap e sensibilidade. */
    public void showSettings() {
        LinearLayout box = panel(LinearLayout.VERTICAL);
        box.setPadding(dp(16), dp(12), dp(16), dp(12));

        TextView title = textView("Definições", 15, COL_TEXT);
        title.setPadding(0, 0, 0, dp(8));
        box.addView(title);

        ScrollView scroll = new ScrollView(activity);
        LinearLayout body = new LinearLayout(activity);
        body.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(body, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        box.addView(scroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        final JSONObject st;
        try { st = new JSONObject(EditorJni.state()); }
        catch (Exception e) { toast("Estado indisponível"); return; }

        // ---- secção: projecto ----
        body.addView(sectionLabel("Projecto"));
        LinearLayout projRow = new LinearLayout(activity);
        projRow.setOrientation(LinearLayout.HORIZONTAL);
        projRow.setGravity(Gravity.CENTER_VERTICAL);
        String projName = st.optString("project", "—");
        if (projName.isEmpty()) projName = "—";
        projRow.addView(textView(projName, 13, COL_TEXT),
                new LinearLayout.LayoutParams(0,
                        ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        Button saveBtn = settingsButton("Gravar cena");
        saveBtn.setOnClickListener(v -> {
            EditorJni.save();
            toast("Cena gravada");
        });
        projRow.addView(saveBtn);
        body.addView(projRow);

        // ---- secção: grelha ----
        body.addView(sectionLabel("Viewport"));
        final boolean[] gridOn = { EditorJni.getGridVisible() };
        LinearLayout gridRow = new LinearLayout(activity);
        gridRow.setOrientation(LinearLayout.HORIZONTAL);
        gridRow.setGravity(Gravity.CENTER_VERTICAL);
        gridRow.setMinimumHeight(dp(48));
        gridRow.addView(textView("Mostrar grelha", 13, COL_TEXT),
                new LinearLayout.LayoutParams(0,
                        ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        final Button gridBtn = settingsButton(gridOn[0] ? "Ligada" : "Desligada");
        gridBtn.setOnClickListener(v -> {
            gridOn[0] = !gridOn[0];
            EditorJni.setGridVisible(gridOn[0]);
            gridBtn.setText(gridOn[0] ? "Ligada" : "Desligada");
        });
        gridRow.addView(gridBtn);
        body.addView(gridRow);

        // ---- secção: snap ----
        body.addView(sectionLabel("Snap"));
        LinearLayout snapToggleRow = new LinearLayout(activity);
        snapToggleRow.setOrientation(LinearLayout.HORIZONTAL);
        snapToggleRow.setGravity(Gravity.CENTER_VERTICAL);
        snapToggleRow.setMinimumHeight(dp(48));
        boolean snapOn = st.optInt("snapOn", 0) == 1;
        snapToggleRow.addView(textView("Snap activo", 13, COL_TEXT),
                new LinearLayout.LayoutParams(0,
                        ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        final Button snapBtn = settingsButton(snapOn ? "Ligado" : "Desligado");
        snapBtn.setOnClickListener(v -> {
            boolean on = EditorJni_getSnapOn();
            EditorJni.toggleSnap(!on);
            snapBtn.setText(!on ? "Ligado" : "Desligado");
        });
        snapToggleRow.addView(snapBtn);
        body.addView(snapToggleRow);

        body.addView(textView("Passo de posição", 12, COL_TEXT_DIM));
        final EditText ePos = numericField((float) st.optDouble("snapPos", 0.5));
        body.addView(ePos);
        body.addView(textView("Passo de rotação (graus)", 12, COL_TEXT_DIM));
        final EditText eRot = numericField((float) st.optDouble("snapRot", 15));
        body.addView(eRot);
        body.addView(textView("Passo de escala", 12, COL_TEXT_DIM));
        final EditText eScl = numericField((float) st.optDouble("snapScale", 0.25));
        body.addView(eScl);
        Button applySnap = settingsButton("Aplicar passos de snap");
        applySnap.setOnClickListener(v -> {
            EditorJni.setSnapValues(parseFloat(ePos, 0.5f),
                    parseFloat(eRot, 15f), parseFloat(eScl, 0.25f));
            toast("Passos de snap aplicados");
        });
        body.addView(applySnap);

        // ---- secção: sensibilidade da câmara ----
        body.addView(sectionLabel("Câmara"));
        float sens = EditorJni.getCameraSensitivity();
        body.addView(textView("Sensibilidade (toque/arrasto) — "
                + String.format(Locale.US, "%.2f", sens), 12, COL_TEXT_DIM));
        final EditText eSens = numericField(sens);
        body.addView(eSens);
        Button applySens = settingsButton("Aplicar sensibilidade");
        applySens.setOnClickListener(v -> {
            float s = Math.max(0.1f, Math.min(4.0f, parseFloat(eSens, 1.0f)));
            EditorJni.setCameraSensitivity(s);
            toast("Sensibilidade: " + String.format(Locale.US, "%.2f", s));
        });
        body.addView(applySens);

        // ---- secção: capturas de crash (bloco 8) ----
        body.addView(sectionLabel("Capturas de crash"));
        LinearLayout crashRow = new LinearLayout(activity);
        crashRow.setOrientation(LinearLayout.HORIZONTAL);
        crashRow.setGravity(Gravity.CENTER_VERTICAL);
        crashRow.setMinimumHeight(dp(48));
        int nCrashes = listCrashFiles().length;
        crashRow.addView(textView(
                nCrashes == 0 ? "Sem capturas" : nCrashes + " captura(s)",
                13, COL_TEXT),
                new LinearLayout.LayoutParams(0,
                        ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        Button crashBtn = settingsButton("Ver capturas");
        crashBtn.setOnClickListener(v -> showCrashCaptures());
        crashRow.addView(crashBtn);
        body.addView(crashRow);

        // fechar
        Button close = settingsButton("Fechar");
        close.setOnClickListener(v -> dismissSettings());
        body.addView(close);

        if (settingsWin != null) settingsWin.dismiss();
        settingsWin = new PopupWindow(box, dp(300), dp(380), true);
        settingsWin.setBackgroundDrawable(new ColorDrawable(COL_PANEL));
        settingsWin.setOutsideTouchable(true);
        settingsWin.showAtLocation(root, Gravity.CENTER, 0, 0);
    }

    // ------------------------------------------ bloco 8: capturas de crash

    /** Ficheiros de crash (crash_*.txt + terminal_*.txt arquivados +
     *  incidentos.log), mais recentes primeiro. A pasta é a MESMA do
     *  núcleo (nativeGetAppFilesRoot via MainActivity.crashesDir()). */
    private java.io.File[] listCrashFiles() {
        try {
            java.io.File[] files = crashDir().listFiles(
                    f -> f != null && f.isFile() &&
                         (f.getName().startsWith("crash_") ||
                          // P2: arquivo da sessão de terminal criado pelo
                          // crash (registo persistente da sessão que
                          // fechou — "a sessão anterior vê-se nas
                          // Capturas de crash")
                          (f.getName().startsWith("terminal_") &&
                           f.getName().endsWith(".txt")) ||
                          f.getName().equals("incidentos.log")));
            if (files == null) return new java.io.File[0];
            java.util.Arrays.sort(files, (a, b) ->
                    Long.compare(b.lastModified(), a.lastModified()));
            return files;
        } catch (Exception e) {
            return new java.io.File[0];
        }
    }

    private java.io.File crashDir() {
        return ((MainActivity) activity).crashesDir();
    }

    private PopupWindow crashWin;

    /** Definições > Capturas de crash: LISTA (nome + data) -> detalhe. */
    public void showCrashCaptures() {
        LinearLayout box = panel(LinearLayout.VERTICAL);
        box.setPadding(dp(12), dp(10), dp(12), dp(10));

        LinearLayout head = new LinearLayout(activity);
        head.setOrientation(LinearLayout.HORIZONTAL);
        head.setGravity(Gravity.CENTER_VERTICAL);
        head.addView(textView("Capturas de crash", 15, COL_TEXT),
                new LinearLayout.LayoutParams(0,
                        ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        Button delAll = settingsButton("Apagar todas");
        delAll.setOnClickListener(v -> {
            for (java.io.File f : listCrashFiles()) f.delete();
            toast("Capturas apagadas");
            dismissCrashWin();
        });
        head.addView(delAll);
        box.addView(head, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));

        ScrollView scroll = new ScrollView(activity);
        LinearLayout list = new LinearLayout(activity);
        list.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(list, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        box.addView(scroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        java.io.File[] files = listCrashFiles();
        if (files.length == 0)
            list.addView(textView("(sem capturas — um crash grava a data, "
                    + "a causa, o stack e as últimas linhas do log aqui)",
                    12, COL_TEXT_DIM));
        for (final java.io.File f : files) {
            LinearLayout row = new LinearLayout(activity);
            row.setOrientation(LinearLayout.VERTICAL);
            row.setMinimumHeight(dp(48));
            row.setPadding(dp(6), dp(6), dp(6), dp(6));
            row.setBackgroundDrawable(new GradientDrawable());
            ((GradientDrawable) row.getBackground()).setColor(COL_PANEL_HI);
            row.addView(textView(f.getName(), 12, COL_TEXT));
            String date = new java.text.SimpleDateFormat(
                    "yyyy-MM-dd HH:mm:ss", java.util.Locale.US)
                    .format(new java.util.Date(f.lastModified()));
            row.addView(textView(date + "  ·  " + f.length() + " B",
                    10, COL_TEXT_DIM));
            row.setOnClickListener(v -> showCrashDetail(f));
            list.addView(row, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT));
        }

        Button close = settingsButton("Fechar");
        close.setOnClickListener(v -> dismissCrashWin());
        box.addView(close, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));

        dismissCrashWin();
        crashWin = new PopupWindow(box, dp(300), dp(340), true);
        crashWin.setBackgroundDrawable(new ColorDrawable(COL_PANEL));
        crashWin.setOutsideTouchable(true);
        crashWin.showAtLocation(root, Gravity.CENTER, 0, 0);
    }

    private void dismissCrashWin() {
        if (crashWin != null) {
            crashWin.dismiss();
            crashWin = null;
        }
    }

    /** Detalhe de uma captura: texto completo + Copiar/Partilhar/Apagar. */
    private void showCrashDetail(final java.io.File f) {
        final String content = readTextFileRaw(f);

        LinearLayout box = panel(LinearLayout.VERTICAL);
        box.setPadding(dp(12), dp(10), dp(12), dp(10));
        box.addView(textView(f.getName(), 13, COL_TEXT));

        ScrollView scroll = new ScrollView(activity);
        TextView txt = textView(content, 11, COL_TEXT_DIM);
        // texto selecionável: copiar um excerto à mão também é possível
        txt.setTextIsSelectable(true);
        scroll.addView(txt, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        box.addView(scroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        LinearLayout actions = new LinearLayout(activity);
        actions.setOrientation(LinearLayout.HORIZONTAL);
        Button copy = settingsButton("Copiar");
        copy.setOnClickListener(v -> {
            android.content.ClipboardManager cm =
                    (android.content.ClipboardManager) activity
                            .getSystemService(Context.CLIPBOARD_SERVICE);
            if (cm != null) {
                cm.setPrimaryClip(android.content.ClipData.newPlainText(
                        "VYGO crash", content));
                toast("Captura copiada");
            }
        });
        Button share = settingsButton("Partilhar");
        share.setOnClickListener(v -> {
            Intent send = new Intent(Intent.ACTION_SEND);
            send.setType("text/plain");
            send.putExtra(Intent.EXTRA_SUBJECT, "VYGO — " + f.getName());
            send.putExtra(Intent.EXTRA_TEXT, content);
            activity.startActivity(Intent.createChooser(send, "Partilhar"));
        });
        Button del = settingsButton("Apagar");
        del.setOnClickListener(v -> {
            if (f.delete()) {
                toast("Captura apagada");
                dismissCrashWin();
                showCrashCaptures();
            } else toast("Não foi possível apagar");
        });
        actions.addView(copy, hor(1));
        actions.addView(share, hor(1));
        actions.addView(del, hor(1));
        box.addView(actions);

        dismissCrashWin();
        crashWin = new PopupWindow(box, dp(320), dp(340), true);
        crashWin.setBackgroundDrawable(new ColorDrawable(COL_PANEL));
        crashWin.setOutsideTouchable(true);
        crashWin.showAtLocation(root, Gravity.CENTER, 0, 0);
    }

    private String readTextFileRaw(java.io.File f) {
        try (java.io.InputStream is = new java.io.FileInputStream(f)) {
            java.io.ByteArrayOutputStream bos = new java.io.ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            int n;
            while ((n = is.read(buf)) > 0) bos.write(buf, 0, n);
            return bos.toString("UTF-8");
        } catch (Exception e) {
            return "(ilegível: " + e + ")";
        }
    }

    /** Consulta rápida do snap activo (poll do estado). */
    private boolean EditorJni_getSnapOn() {
        try {
            return new JSONObject(EditorJni.state()).optInt("snapOn", 0) == 1;
        } catch (Exception e) { return false; }
    }

    private Button settingsButton(String label) {
        Button b = new Button(activity);
        b.setText(label);
        b.setTextColor(COL_TEXT);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        b.setAllCaps(false);
        b.setBackgroundColor(COL_PANEL_HI);
        b.setSingleLine(true);
        b.setPadding(dp(10), 0, dp(10), 0);
        b.setMinHeight(dp(48));
        b.setMinimumHeight(dp(48));
        return b;
    }

    public void dismissSettings() {
        if (settingsWin != null) {
            settingsWin.dismiss();
            settingsWin = null;
        }
    }

    private void resetLayout() {
        hierOpen = true; inspOpen = false; bottomTab = -1; bottomSheetDp = 110;
        applyPanelSizes();
        saveLayout();
        toast("Disposição reposta");
    }

    // ------------------------------------------------------------ esquerda

    // FIX 1/FIX 3: botão da esquerda = ícone + NOME CURTO por baixo;
    // altura 54dp => 6 botões = 324dp <= 360dp (todos visíveis sem
    // scroll no pior caso do enunciado; o ScrollView fica para ecrãs
    // ainda mais pequenos).
    private LinearLayout toolButton(String icon, String label,
                                    View.OnClickListener l) {
        LinearLayout b = new LinearLayout(activity);
        b.setOrientation(LinearLayout.VERTICAL);
        b.setGravity(Gravity.CENTER_HORIZONTAL | Gravity.CENTER_VERTICAL);
        b.setClickable(true);
        b.setFocusable(true);
        b.setOnClickListener(l);

        ImageView ic = new ImageView(activity);
        ic.setImageDrawable(VectorIcons.get(activity, icon));
        ic.setColorFilter(COL_TEXT_DIM);
        b.addView(ic, new LinearLayout.LayoutParams(dp(24), dp(24)));

        TextView t = textView(label, 9, COL_TEXT_DIM);
        t.setMaxLines(1);
        b.addView(t, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        return b;
    }

    private LinearLayout buildLeftBar() {
        LinearLayout bar = new LinearLayout(activity);
        bar.setOrientation(LinearLayout.VERTICAL);
        bar.setBackgroundColor(COL_PANEL);
        bar.setGravity(Gravity.CENTER_HORIZONTAL);
        bar.setPadding(0, dp(2), 0, dp(2));

        // Escolher/Mover/Rodar/Escalar — ferramenta activa em vermelho
        // P6: altura FIXA 54dp (sem peso) para o ScrollView poder scrollar
        String[] tools = {"select", "move", "rotate", "scale"};
        String[] toolNames = {"Escolher", "Mover", "Rodar", "Escalar"};
        for (int i = 0; i < tools.length; i++) {
            final int idx = i;
            LinearLayout b = toolButton(tools[i], toolNames[i],
                    v -> EditorJni.setTool(idx));
            b.setId(View.generateViewId());
            toolButtonIds[i] = b.getId();
            bar.addView(b, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, dp(54)));
        }

        // Global/Local
        LinearLayout spaceBtn = toolButton("space_global", "Local",
                v -> {
                    int cur = parseSpace();
                    EditorJni.setSpace(cur == 0 ? 1 : 0);
                });
        spaceBtn.setId(View.generateViewId());
        spaceBtnId = spaceBtn.getId();
        bar.addView(spaceBtn, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(54)));

        // Snap: toque alterna; toque LONGO abre os valores
        LinearLayout snapBtn = toolButton("snap", "Snap", v -> {
            int on = parseSnapOn();
            EditorJni.toggleSnap(on == 0);
        });
        snapBtn.setOnLongClickListener(v -> { showSnapDialog(v); return true; });
        snapBtn.setId(View.generateViewId());
        snapBtnId = snapBtn.getId();
        bar.addView(snapBtn, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(54)));
        return bar;
    }

    private void applyPanelSizes() {
        // FASE 4 (bloco 4): MODO JOGO = ecrã inteiro na mesma janela —
        // topbar/barras/painéis escondidos; só o overlay do play fica
        // (pausar/parar/terminal). O rect da viewport passa a ser a
        // janela inteira (pushViewportRect abaixo).
        final boolean inPlay = playMode != 0;
        if (topBar != null) {
            topBar.getLayoutParams().height =
                    inPlay ? 0 : dp(TOP_BAR_DP);
            topBar.requestLayout();
        }
        if (leftScroll != null) {
            leftScroll.getLayoutParams().width =
                    inPlay ? 0 : dp(LEFT_BAR_DP);
            leftScroll.requestLayout();
        }
        if (playBar != null)
            playBar.setVisibility(inPlay ? View.VISIBLE : View.GONE);
        // P6: SÓ UM PAINEL GRANDE (hierarquia XOR inspector) — ambos
        // abertos comiam 412dp dos 800dp do ecrã base e a viewport
        // ficava numa tira. A regra aplica-se também ao layout
        // persistido antigo (migração na leitura).
        if (hierOpen && inspOpen) inspOpen = false;
        if (hierPanel != null) {
            hierPanel.getLayoutParams().width =
                    inPlay ? 0 : (hierOpen ? dp(180) : 0);
            hierPanel.requestLayout();
        }
        if (inspPanel != null) {
            inspPanel.getLayoutParams().width =
                    inPlay ? 0 : (inspOpen ? dp(232) : 0);
            inspPanel.requestLayout();
        }
        if (bottomSheet != null) {
            bottomSheet.getLayoutParams().height =
                    bottomTab >= 0 ? dp(bottomSheetDp) : 0;
            bottomSheet.requestLayout();
        }
        updateToggleStates();
        // P3 (alinhamento toque/raio): comunica ao núcleo o rect LIVRE
        // da viewport (px lógicos da janela SDL) — o CursorRay e o
        // aspecto da câmara passam a usar a área VISÍVEL. Coordenadas
        // da UI Android == janela SDL (a UI está por cima da surface).
        pushViewportRect();
    }

    /** P3: calcula o rect livre da viewport e envia-o ao núcleo. */
    private void pushViewportRect() {
        if (root == null || root.getWidth() == 0) return; // pré-layout
        // margens: barra topo + rail esquerda + painel de hierarquia
        // (ESQUERDA, a seguir ao rail) + inspector (DIREITA) + folha
        // inferior (terminal/assets). Hierarquia e inspector são
        // mutuamente exclusivos (P6) — no máximo um deles conta.
        float left = dp(LEFT_BAR_DP) + (hierOpen ? dp(180) : 0);
        float right = inspOpen ? dp(232) : 0;
        float top = dp(TOP_BAR_DP);
        float bottom = bottomTab >= 0 ? dp(bottomSheetDp) : 0;
        float w = root.getWidth() - left - right;
        float h = root.getHeight() - top - bottom;
        if (w < 1 || h < 1) { w = root.getWidth(); h = root.getHeight(); }
        try {
            EditorJni.setViewportRect(left, top, w, h);
        } catch (Throwable ignored) { }
    }

    private void setBottomTab(int tab, boolean toggleIfSame) {
        if (bottomTab == tab && toggleIfSame) bottomTab = -1;
        else bottomTab = tab;
        applyPanelSizes();
        updateToggleStates();
        saveLayout();
    }

    // --------------------------------------------------------- hierarquia

    private LinearLayout buildHierarchyPanel() {
        LinearLayout p = panel(LinearLayout.VERTICAL);

        LinearLayout head = new LinearLayout(activity);
        head.setOrientation(LinearLayout.HORIZONTAL);
        head.setGravity(Gravity.CENTER_VERTICAL);
        head.setPadding(dp(8), dp(4), dp(4), dp(4));
        head.addView(textView("Hierarquia", 13, COL_TEXT),
                new LinearLayout.LayoutParams(0,
                        ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        // FIX 4: botão "+" BEM VISÍVEL — pill vermelho (acento) com
        // bordo, 44x44dp; antes era uma barrinha 4x20 ilegível.
        LinearLayout addBtn = new LinearLayout(activity);
        addBtn.setGravity(Gravity.CENTER);
        addBtn.setMinimumWidth(dp(44));
        addBtn.setMinimumHeight(dp(44));
        android.graphics.drawable.GradientDrawable addBg =
                new android.graphics.drawable.GradientDrawable();
        addBg.setColor(COL_ACCENT);
        addBg.setCornerRadius(dp(22));
        addBg.setStroke(dp(2), Color.WHITE);
        addBtn.setBackground(addBg);
        ImageView addIc = new ImageView(activity);
        addIc.setImageDrawable(VectorIcons.get(activity, "add"));
        addIc.setColorFilter(Color.WHITE);
        addBtn.addView(addIc, new LinearLayout.LayoutParams(dp(24), dp(24)));
        addBtn.setOnClickListener(v -> showAddMenu(v));
        head.addView(addBtn, new LinearLayout.LayoutParams(
                dp(44), dp(44)));
        p.addView(head, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));

        ScrollView scroll = new ScrollView(activity);
        hierList = new LinearLayout(activity);
        hierList.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(hierList, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        p.addView(scroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        return p;
    }

    // A7/B1: janela "Adicionar objecto" (em vez do menu comprido).
    // O PopupMenu antigo quebrava o cabeçalho de categoria "— 3D" em
    // duas linhas ("—" e "3D") e não tinha pesquisa nem descrição.
    // Agora: categorias com título próprio, ícone por tipo, pesquisa
    // por nome e botão Criar (tudo >= 48dp, tema escuro VYGO).
    private PopupWindow addObjectWin;
    private EditText addObjectSearch;
    private LinearLayout addObjectList;
    private int addObjectSelected = -1; // índice no catálogo

    private void showAddObjectDialog() {
        LinearLayout box = panel(LinearLayout.VERTICAL);
        box.setPadding(dp(12), dp(10), dp(12), dp(10));

        TextView title = textView("Adicionar objecto", 15, COL_TEXT);
        title.setPadding(0, 0, 0, dp(6));
        box.addView(title);

        addObjectSearch = new EditText(activity);
        addObjectSearch.setHint("Pesquisar (ex.: esfera, luz)");
        addObjectSearch.setTextColor(COL_TEXT);
        addObjectSearch.setHintTextColor(COL_TEXT_DIM);
        addObjectSearch.setSingleLine();
        addObjectSearch.setMinimumHeight(dp(48));
        addObjectSearch.addTextChangedListener(
                new android.text.TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int a,
                    int b, int c) { }
            @Override public void onTextChanged(CharSequence s, int a,
                    int b, int c) { rebuildAddObjectList(); }
            @Override public void afterTextChanged(android.text.Editable s) { }
        });
        box.addView(addObjectSearch, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));

        ScrollView scroll = new ScrollView(activity);
        addObjectList = new LinearLayout(activity);
        addObjectList.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(addObjectList, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        box.addView(scroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        Button create = new Button(activity);
        create.setText("Criar");
        create.setMinimumHeight(dp(48));
        create.setOnClickListener(v -> {
            if (addObjectSelected >= 0) {
                EditorJni.createObject(addObjectSelected);
                dismissAddObject();
            } else {
                toast("Escolhe primeiro um tipo de objecto");
            }
        });
        box.addView(create, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));

        rebuildAddObjectList();

        dismissAddObject();
        addObjectWin = new PopupWindow(box, dp(300), dp(320), true);
        addObjectWin.setBackgroundDrawable(new ColorDrawable(COL_PANEL));
        addObjectWin.setOutsideTouchable(true);
        addObjectWin.showAtLocation(root, Gravity.CENTER, 0, 0);
    }

    private void dismissAddObject() {
        if (addObjectWin != null) {
            addObjectWin.dismiss();
            addObjectWin = null;
        }
    }

    /** Descrição curta por tipo (janela Adicionar objecto). */
    private String typeDescription(String id) {
        switch (id) {
            case "empty": return "Objecto vazio (só transformação)";
            case "camera": return "Câmara de jogo com cone de visão";
            case "light_dir": return "Sol — luz paralela sem posição";
            case "light_point": return "Luz omnidireccional com alcance";
            case "light_spot": return "Foco com ângulo e alcance";
            default: return "Primitiva 3D com malha e material";
        }
    }

    private void rebuildAddObjectList() {
        if (addObjectList == null) return;
        addObjectList.removeAllViews();
        final List<String[]> catalog = parseCatalog();
        final String query = (addObjectSearch != null)
                ? addObjectSearch.getText().toString().trim().toLowerCase()
                : "";
        String lastCat = null;
        for (int i = 0; i < catalog.size(); i++) {
            String[] e = catalog.get(i); // [0]=id [1]=nome [2]=categoria [3]=ícone
            if (!query.isEmpty()
                    && !e[1].toLowerCase().contains(query)
                    && !e[0].toLowerCase().contains(query))
                continue;
            if (!e[2].equals(lastCat)) { // cabeçalho de categoria (não "-"
                lastCat = e[2];
                TextView cat = textView(e[2], 12, COL_ACCENT);
                cat.setPadding(dp(4), dp(8), 0, dp(2));
                addObjectList.addView(cat);
            }
            final int idx = i;
            LinearLayout row = new LinearLayout(activity);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setMinimumHeight(dp(48));
            row.setPadding(dp(4), 0, dp(4), 0);
            ImageView ic = new ImageView(activity);
            ic.setImageDrawable(VectorIcons.get(activity, "obj_" + e[3]));
            ic.setColorFilter(idx == addObjectSelected
                    ? COL_ACCENT : COL_TEXT_DIM);
            row.addView(ic, sized(dp(26), dp(26)));
            LinearLayout txt = new LinearLayout(activity);
            txt.setOrientation(LinearLayout.VERTICAL);
            txt.addView(textView(e[1], 13,
                    idx == addObjectSelected ? COL_TEXT : COL_TEXT));
            txt.addView(textView(typeDescription(e[0]), 10, COL_TEXT_DIM));
            row.addView(txt, new LinearLayout.LayoutParams(
                    0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            row.setOnClickListener(v -> {
                addObjectSelected = idx;
                rebuildAddObjectList();
            });
            row.setBackgroundColor(idx == addObjectSelected
                    ? COL_PANEL_HI : Color.TRANSPARENT);
            addObjectList.addView(row, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT));
        }
        if (addObjectList.getChildCount() == 0)
            addObjectList.addView(textView("(sem resultados)", 12,
                    COL_TEXT_DIM));
    }

    private void showAddMenu(View anchor) {
        showAddObjectDialog(); // B1: janela em vez do menu comprido
    }

    /** Linha da hierarquia: ícone por tipo + nome; filhos indentados. */
    private void addHierarchyRow(LinearLayout parent, JSONObject node,
                                 int depth) {
        final long id = node.optLong("id", 0);
        final String name = node.optString("name", "?");
        boolean sel = node.optInt("sel", 0) == 1;
        String icon = node.optString("icon", "empty");

        LinearLayout row = new LinearLayout(activity);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(6) + dp(14) * depth, 0, dp(6), 0);
        row.setMinimumHeight(dp(48)); // alvo de toque >= 48dp
        row.setBackgroundColor(sel ? COL_PANEL_HI : Color.TRANSPARENT);

        ImageView ic = new ImageView(activity);
        ic.setImageDrawable(VectorIcons.get(activity, "obj_" + icon));
        ic.setColorFilter(sel ? COL_ACCENT : COL_TEXT_DIM);
        row.addView(ic, sized(dp(22), dp(22)));

        TextView label = textView(name, 13, sel ? COL_TEXT : COL_TEXT_DIM);
        row.addView(label, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        // toque selecciona; toque longo: renomear/duplicar/apagar/filho
        row.setOnClickListener(v -> EditorJni.select(id));
        row.setOnLongClickListener(v -> {
            showObjectMenu(v, id, name);
            return true;
        });

        parent.addView(row, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));

        JSONArray children = node.optJSONArray("children");
        if (children != null)
            for (int i = 0; i < children.length(); i++)
                addHierarchyRow(parent, children.optJSONObject(i), depth + 1);
    }

    private void showObjectMenu(View anchor, long id, String name) {
        PopupMenu pm = new PopupMenu(activity, anchor);
        pm.getMenu().add("Renomear");
        pm.getMenu().add("Duplicar");
        pm.getMenu().add("Apagar");
        pm.getMenu().add("Criar filho");
        pm.setOnMenuItemClickListener(item -> {
            String t = String.valueOf(item.getTitle());
            if (t.equals("Renomear")) showRename(id, name);
            else if (t.equals("Duplicar")) EditorJni.duplicate();
            else if (t.equals("Apagar")) EditorJni.deleteSelected();
            else if (t.equals("Criar filho")) EditorJni.createChild(id);
            return true;
        });
        pm.show();
    }

    private void showRename(long id, String current) {
        LinearLayout box = panel(LinearLayout.VERTICAL);
        box.setPadding(dp(16), dp(12), dp(16), dp(12));
        box.addView(textView("Renomear objecto", 12, COL_TEXT_DIM));
        final EditText input = new EditText(activity);
        input.setText(current);
        input.setTextColor(COL_TEXT);
        input.setSingleLine();
        box.addView(input);
        Button ok = new Button(activity);
        ok.setText("OK");
        ok.setOnClickListener(v -> {
            String n = input.getText().toString().trim();
            if (!n.isEmpty()) EditorJni.rename(id, n);
            dismissActivePopover();
        });
        box.addView(ok);
        showPopover(box);
    }

    // ----------------------------------------------------------- inspector

    private LinearLayout buildInspectorPanel() {
        LinearLayout p = panel(LinearLayout.VERTICAL);

        ScrollView scroll = new ScrollView(activity);
        inspContent = new LinearLayout(activity);
        inspContent.setOrientation(LinearLayout.VERTICAL);
        inspContent.setPadding(dp(8), dp(6), dp(8), dp(12));
        scroll.addView(inspContent, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        p.addView(scroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        return p;
    }

    // ------------------------------------- B2: inspector por secções

    // secções recolhíveis (persistem durante a sessão; Godot-like)
    private final boolean[] secNameOpen = {true};
    private final boolean[] secActiveOpen = {true};
    private final boolean[] secTrsOpen = {true};
    private final boolean[] secCompsOpen = {true};

    /** Cabeçalho de secção recolhível (toque abre/fecha). */
    private LinearLayout sectionHeader(String label, final boolean[] open) {
        LinearLayout h = new LinearLayout(activity);
        h.setOrientation(LinearLayout.HORIZONTAL);
        h.setGravity(Gravity.CENTER_VERTICAL);
        h.setMinimumHeight(dp(48));
        h.setPadding(dp(2), 0, dp(2), 0);
        ImageView arrow = new ImageView(activity);
        arrow.setImageDrawable(VectorIcons.get(activity,
                open[0] ? "chevron_down" : "chevron_right"));
        arrow.setColorFilter(COL_ACCENT);
        h.addView(arrow, sized(dp(22), dp(22)));
        TextView t = textView(label, 13, COL_ACCENT);
        h.addView(t, new LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        h.setOnClickListener(v -> {
            open[0] = !open[0];
            buildInspectorContent(lastInspectorObj);
        });
        return h;
    }

    private JSONObject lastInspectorObj = null;

    /** Reconstrói o inspector a partir do snapshot JSON (B2: secções). */
    private void buildInspectorContent(JSONObject obj) {
        inspContent.removeAllViews();
        lastInspectorObj = obj;
        if (obj == null || !obj.has("id")) {
            inspContent.addView(textView("(nada seleccionado — toca num "
                    + "objecto na hierarquia ou no 3D)", 13, COL_TEXT_DIM));
            return;
        }
        final long id = obj.optLong("id", 0);

        // ---- secção: NOME ----
        inspContent.addView(sectionHeader("Nome", secNameOpen));
        if (secNameOpen[0])
        {
            final EditText name = new EditText(activity);
            name.setText(obj.optString("name", "?"));
            name.setTextColor(COL_TEXT);
            name.setSingleLine();
            name.setImeOptions(EditorInfo.IME_ACTION_DONE);
            // B2: aplica LOGO (Done/foco perdido) — sem botão "Aplicar"
            name.setOnEditorActionListener((v, action, ev) -> {
                if (action == EditorInfo.IME_ACTION_DONE) {
                    String n = name.getText().toString().trim();
                    if (!n.isEmpty()) EditorJni.rename(id, n);
                    return true;
                }
                return false;
            });
            name.setOnFocusChangeListener((v, hasFocus) -> {
                if (!hasFocus) {
                    String n = name.getText().toString().trim();
                    if (!n.isEmpty()
                            && !n.equals(obj.optString("name", "?")))
                        EditorJni.rename(id, n);
                }
            });
            inspContent.addView(name, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT));
        }

        // ---- secção: ACTIVO ----
        inspContent.addView(sectionHeader("Activo", secActiveOpen));
        if (secActiveOpen[0])
        {
            LinearLayout row = new LinearLayout(activity);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setMinimumHeight(dp(48));
            boolean active = obj.optInt("active", 1) == 1;
            row.addView(textView(active ? "Objecto activo" : "Objecto inactivo",
                    12, active ? COL_TEXT : COL_TEXT_DIM),
                    new LinearLayout.LayoutParams(0,
                            ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            Button toggle = settingsButton(active ? "Desactivar" : "Activar");
            toggle.setOnClickListener(v -> EditorJni.toggleActive(id));
            row.addView(toggle);
            inspContent.addView(row);
        }

        // ---- secção: TRANSFORMAÇÃO ----
        inspContent.addView(sectionHeader("Transformação", secTrsOpen));
        if (secTrsOpen[0])
        {
            final float[] p = jsonArrayFloats(obj.optJSONArray("pos"), 0, 0, 0);
            final float[] r = jsonArrayFloats(obj.optJSONArray("rot"), 0, 0, 0);
            final float[] s = jsonArrayFloats(obj.optJSONArray("scale"), 1, 1, 1);
            inspContent.addView(textView("Posição", 11, COL_TEXT_DIM));
            inspContent.addView(trsRow(id, p, r, s, 0));
            inspContent.addView(textView("Rotação (graus)", 11, COL_TEXT_DIM));
            inspContent.addView(trsRow(id, p, r, s, 1));
            inspContent.addView(textView("Escala", 11, COL_TEXT_DIM));
            inspContent.addView(trsRow(id, p, r, s, 2));
        }

        // ---- secção: COMPONENTES ----
        inspContent.addView(sectionHeader("Componentes", secCompsOpen));
        if (secCompsOpen[0])
        {
            JSONArray comps = obj.optJSONArray("comps");
            int nComps = 0;
            if (comps != null)
            {
                for (int i = 0; i < comps.length(); i++)
                {
                    JSONObject c = comps.optJSONObject(i);
                    String type = c != null ? c.optString("type", "") : "";
                    if (type.equals("mesh"))
                    {
                        inspContent.addView(compRow("Malha (renderer)"));
                        ++nComps;
                    }
                    else if (type.equals("camera"))
                    {
                        inspContent.addView(compRow("Câmara"));
                        ++nComps;
                    }
                    else if (type.equals("light"))
                    {
                        addLightSection(id, c);
                        ++nComps;
                    }
                    else if (type.equals("body"))
                    {
                        addBodySection(id, c); // FASE 4 (bloco 2)
                        ++nComps;
                    }
                    else if (type.equals("collider"))
                    {
                        addColliderSection(id, c); // FASE 4 (bloco 3)
                        ++nComps;
                    }
                }
            }
            if (nComps == 0)
                inspContent.addView(textView("(sem componentes)", 11,
                        COL_TEXT_DIM));
            // B2: "+ Componente" FUNCIONAL — adiciona um dos componentes
            // existentes no núcleo (VLight / VCamera / VMeshRenderer)
            Button addComp = new Button(activity);
            addComp.setText("+ Componente");
            addComp.setOnClickListener(v -> showAddComponentMenu(v, id, obj));
            addComp.setMinimumHeight(dp(48));
            inspContent.addView(addComp, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT));
        }
    }

    /** B2: menu de adição de componente (os que o núcleo suporta). */
    private void showAddComponentMenu(View anchor, long id, JSONObject obj) {
        PopupMenu pm = new PopupMenu(activity, anchor);
        JSONArray comps = obj.optJSONArray("comps");
        boolean hasMesh = false, hasCam = false, hasLight = false;
        boolean hasBody = false, hasCol = false;
        if (comps != null)
            for (int i = 0; i < comps.length(); i++) {
                String t = comps.optJSONObject(i).optString("type", "");
                if (t.equals("mesh")) hasMesh = true;
                if (t.equals("camera")) hasCam = true;
                if (t.equals("light")) hasLight = true;
                if (t.equals("body")) hasBody = true; // FASE 4
                if (t.equals("collider")) hasCol = true; // FASE 4 (b3)
            }
        if (!hasMesh) pm.getMenu().add("Malha (renderer)");
        if (!hasCam) pm.getMenu().add("Câmara");
        if (!hasBody) pm.getMenu().add("Corpo físico (estático/rígido)");
        if (!hasCol) pm.getMenu().add("Colisor físico (caixa)");
        if (!hasLight) pm.getMenu().add("Luz direccional");
        if (!hasLight) pm.getMenu().add("Luz pontual");
        if (!hasLight) pm.getMenu().add("Luz foco (spot)");
        pm.getMenu().add("(nada — o objecto já tem tudo)");
        pm.setOnMenuItemClickListener(item -> {
            String t = String.valueOf(item.getTitle());
            if (t.startsWith("Malha")) EditorJni.addComponent(id, "mesh");
            else if (t.startsWith("Câmara")) EditorJni.addComponent(id, "camera");
            else if (t.startsWith("Corpo físico")) EditorJni.addComponent(id, "body");
            else if (t.startsWith("Colisor")) EditorJni.addComponent(id, "collider_box");
            else if (t.startsWith("Luz direccional")) EditorJni.addComponent(id, "light_dir");
            else if (t.startsWith("Luz pontual")) EditorJni.addComponent(id, "light_point");
            else if (t.startsWith("Luz foco")) EditorJni.addComponent(id, "light_spot");
            return true;
        });
        pm.show();
    }

    private void addLightSection(long id, JSONObject light) {
        LinearLayout box = panel(LinearLayout.VERTICAL);
        box.setPadding(dp(8), dp(8), dp(8), dp(8));
        box.addView(textView("Luz", 13, COL_TEXT));

        final int ltype = light.optInt("ltype", 0);
        box.addView(textView(ltype == 0 ? "Direccional"
                : ltype == 1 ? "Pontual" : "Foco (spot)", 11, COL_TEXT_DIM));

        final float[] col = jsonArrayFloats(light.optJSONArray("color"),
                1, 1, 0.9f);
        final float intensity = (float) light.optDouble("intensity", 1);
        final float range = (float) light.optDouble("range", 10);
        final float inner = (float) light.optDouble("inner", 25);
        final float outer = (float) light.optDouble("outer", 35);
        final boolean on = light.optInt("on", 1) == 1;

        // B2: selector de COR — swatch + 3 campos R G B
        box.addView(textView("Cor", 11, COL_TEXT_DIM));
        LinearLayout cRow = new LinearLayout(activity);
        cRow.setOrientation(LinearLayout.HORIZONTAL);
        cRow.setGravity(Gravity.CENTER_VERTICAL);
        final View swatch = new View(activity);
        android.graphics.drawable.GradientDrawable sw =
                new android.graphics.drawable.GradientDrawable();
        sw.setColor(Color.rgb((int) (col[0] * 255), (int) (col[1] * 255),
                (int) (col[2] * 255)));
        sw.setCornerRadius(dp(6));
        swatch.setBackground(sw);
        swatch.setMinimumWidth(dp(40));
        swatch.setMinimumHeight(dp(40));
        cRow.addView(swatch, new LinearLayout.LayoutParams(dp(44), dp(44)));
        final EditText eR = numericField(col[0]);
        final EditText eG = numericField(col[1]);
        final EditText eB = numericField(col[2]);
        cRow.addView(eR, hor(1));
        cRow.addView(eG, hor(1));
        cRow.addView(eB, hor(1));
        box.addView(cRow);

        box.addView(textView("Intensidade", 11, COL_TEXT_DIM));
        final EditText eI = numericField(intensity);
        box.addView(eI);

        final EditText eRange, eOuter, eInner; // null quando não aplicável
        if (ltype == 0) {
            eRange = null; eOuter = null; eInner = null;
        } else {
            box.addView(textView("Alcance", 11, COL_TEXT_DIM));
            eRange = numericField(range);
            box.addView(eRange);
            if (ltype == 2) { // ângulo só no spot
                box.addView(textView("Ângulo externo/interno (graus)", 11,
                        COL_TEXT_DIM));
                eOuter = numericField(outer);
                eInner = numericField(inner);
                LinearLayout aRow = new LinearLayout(activity);
                aRow.setOrientation(LinearLayout.HORIZONTAL);
                aRow.addView(eOuter, hor(1));
                aRow.addView(eInner, hor(1));
                box.addView(aRow);
            } else {
                eOuter = null; eInner = null;
            }
        }

        // B2: aplica LOGO (ao perder o foco / escolher cor / Done) —
        // SEM botão "Aplicar". Fecha sobre os campos JÁ declarados.
        final Runnable apply = () -> {
            float defRange = (ltype == 0) ? 10 : range;
            EditorJni.setLight(id,
                    clamp01(parseFloat(eR, col[0])),
                    clamp01(parseFloat(eG, col[1])),
                    clamp01(parseFloat(eB, col[2])),
                    Math.max(0, parseFloat(eI, intensity)),
                    eRange != null ? parseFloat(eRange, range) : defRange,
                    eOuter != null ? parseFloat(eOuter, outer) : outer,
                    eInner != null ? parseFloat(eInner, inner) : inner);
        };
        // toque no swatch abre um picker rápido de cores predefinidas
        swatch.setOnClickListener(v -> showColorPicker(v, rgb -> {
            eR.setText(String.format(Locale.US, "%.2f",
                    ((rgb >> 16) & 0xFF) / 255.0f));
            eG.setText(String.format(Locale.US, "%.2f",
                    ((rgb >> 8) & 0xFF) / 255.0f));
            eB.setText(String.format(Locale.US, "%.2f",
                    (rgb & 0xFF) / 255.0f));
            apply.run();
        }));

        // B2: aplicação IMEDIATA ao perder o foco (todos os campos)
        for (EditText e : new EditText[]{eR, eG, eB, eI, eRange, eOuter,
                eInner})
            if (e != null)
                e.setOnFocusChangeListener((v, hasFocus) -> {
                    if (!hasFocus) apply.run();
                });

        Button toggle = new Button(activity);
        toggle.setText(on ? "Desactivar" : "Activar");
        toggle.setMinimumHeight(dp(48));
        toggle.setOnClickListener(v -> EditorJni.toggleLightEnabled(id));
        box.addView(toggle);
        inspContent.addView(box);
    }

    private float clamp01(float v) { return Math.max(0f, Math.min(1f, v)); }

    /** FASE 4 (bloco 3): secção do COLISOR no inspector Android.
     * Forma (caixa/esfera/cápsula/plano/malha), tamanho, offset/rotação
     * LOCAL e trigger — os mesmos campos do inspector ImGui. */
    private void addColliderSection(long id, JSONObject col) {
        LinearLayout box = panel(LinearLayout.VERTICAL);
        box.setPadding(dp(8), dp(8), dp(8), dp(8));
        box.addView(textView("Colisor", 13, COL_TEXT));

        final int shape = col.optInt("shape", 0);
        final float[] size = jsonArrayFloats(col.optJSONArray("size"),
                0.5f, 0.5f, 0.5f);
        final float[] off = jsonArrayFloats(col.optJSONArray("offset"),
                0, 0, 0);
        final float[] rot = jsonArrayFloats(col.optJSONArray("rot"),
                0, 0, 0);
        final boolean trig = col.optInt("trigger", 0) == 1;
        final String mesh = col.optString("mesh", "cube");

        box.addView(textView("Forma", 11, COL_TEXT_DIM));
        LinearLayout sRow = new LinearLayout(activity);
        sRow.setOrientation(LinearLayout.HORIZONTAL);
        final String[] names = {"Caixa", "Esfera", "Cáps.", "Plano",
                "Malha"};
        for (int s = 0; s < 5; s++) {
            Button b = settingsButton(names[s]);
            if (s == shape) b.setTextColor(0xFF9F4EEB); // realce roxo
            final int sh = s;
            b.setOnClickListener(v -> EditorJni.setColliderShape(id, sh));
            sRow.addView(b, hor(1));
        }
        box.addView(sRow);

        final EditText eSx, eSy, eSz; // tamanho (campos por forma)
        final EditText eOx, eOy, eOz; // offset local
        final EditText eRx, eRy, eRz; // rotação local (graus)
        if (shape == 1) { // esfera: só raio
            box.addView(textView("Raio (size.x)", 11, COL_TEXT_DIM));
            eSx = numericField(size[0]); box.addView(eSx);
            eSy = null; eSz = null;
        } else if (shape == 2) { // cápsula: raio + meia-altura
            box.addView(textView("Raio / meia-altura cilindro", 11,
                    COL_TEXT_DIM));
            eSx = numericField(size[0]); eSy = numericField(size[1]);
            LinearLayout r = new LinearLayout(activity);
            r.setOrientation(LinearLayout.HORIZONTAL);
            r.addView(eSx, hor(1)); r.addView(eSy, hor(1));
            box.addView(r); eSz = null;
        } else if (shape == 3) { // plano: meio-lado
            box.addView(textView("Meio-lado (size.x)", 11, COL_TEXT_DIM));
            eSx = numericField(size[0]); box.addView(eSx);
            eSy = null; eSz = null;
        } else { // caixa/malha: 3 campos
            box.addView(textView("Tamanho (x,y,z)", 11, COL_TEXT_DIM));
            eSx = numericField(size[0]); eSy = numericField(size[1]);
            eSz = numericField(size[2]);
            LinearLayout r = new LinearLayout(activity);
            r.setOrientation(LinearLayout.HORIZONTAL);
            r.addView(eSx, hor(1)); r.addView(eSy, hor(1));
            r.addView(eSz, hor(1));
            box.addView(r);
        }
        if (shape == 4) { // malha: nome do asset
            box.addView(textView("Malha (só estática no Play)", 11,
                    COL_TEXT_DIM));
            final EditText eM = new EditText(activity);
            eM.setText(mesh);
            eM.setTextColor(COL_TEXT);
            eM.setSingleLine();
            eM.setOnFocusChangeListener((v, hasFocus) -> {
                if (!hasFocus)
                    EditorJni.setColliderMesh(id,
                            eM.getText().toString().trim());
            });
            box.addView(eM);
        }

        box.addView(textView("Offset local (x,y,z)", 11, COL_TEXT_DIM));
        LinearLayout oRow = new LinearLayout(activity);
        oRow.setOrientation(LinearLayout.HORIZONTAL);
        eOx = numericField(off[0]); eOy = numericField(off[1]);
        eOz = numericField(off[2]);
        oRow.addView(eOx, hor(1)); oRow.addView(eOy, hor(1));
        oRow.addView(eOz, hor(1));
        box.addView(oRow);
        box.addView(textView("Rotação local (graus)", 11, COL_TEXT_DIM));
        LinearLayout rRow = new LinearLayout(activity);
        rRow.setOrientation(LinearLayout.HORIZONTAL);
        eRx = numericField(rot[0]); eRy = numericField(rot[1]);
        eRz = numericField(rot[2]);
        rRow.addView(eRx, hor(1)); rRow.addView(eRy, hor(1));
        rRow.addView(eRz, hor(1));
        box.addView(rRow);

        final Button trigBtn = settingsButton(trig
                ? "Trigger: LIGADO (não bloqueia)" : "Trigger: desligado");
        final boolean[] trigState = {trig};
        trigBtn.setOnClickListener(v -> {
            trigState[0] = !trigState[0];
            trigBtn.setText(trigState[0]
                    ? "Trigger: LIGADO (não bloqueia)"
                    : "Trigger: desligado");
            EditorJni.setColliderTrigger(id, trigState[0]);
        });
        box.addView(trigBtn);

        // aplica LOGO ao perder o foco (mesma política dos outros campos)
        final Runnable apply = () -> EditorJni.setColliderSize(id,
                eSx != null ? Math.max(0.01f, parseFloat(eSx, size[0]))
                        : size[0],
                eSy != null ? Math.max(0f, parseFloat(eSy, size[1]))
                        : size[1],
                eSz != null ? Math.max(0.01f, parseFloat(eSz, size[2]))
                        : size[2]);
        final Runnable applyOff = () -> EditorJni.setColliderOffset(id,
                parseFloat(eOx, off[0]), parseFloat(eOy, off[1]),
                parseFloat(eOz, off[2]));
        final Runnable applyRot = () -> EditorJni.setColliderRotation(id,
                parseFloat(eRx, rot[0]), parseFloat(eRy, rot[1]),
                parseFloat(eRz, rot[2]));
        for (EditText e : new EditText[]{eSx, eSy, eSz})
            if (e != null)
                e.setOnFocusChangeListener((v, hasFocus) -> {
                    if (!hasFocus) apply.run();
                });
        for (EditText e : new EditText[]{eOx, eOy, eOz})
            e.setOnFocusChangeListener((v, hasFocus) -> {
                if (!hasFocus) applyOff.run();
            });
        for (EditText e : new EditText[]{eRx, eRy, eRz})
            e.setOnFocusChangeListener((v, hasFocus) -> {
                if (!hasFocus) applyRot.run();
            });
        inspContent.addView(box);
    }

    /** FASE 4 (bloco 2): secção do CORPO FÍSICO no inspector Android.
     * Tipo de movimento (estático/rígido/cinemático), massa, atrito,
     * ressalto e gravidade — os mesmos campos do inspector ImGui. */
    private void addBodySection(long id, JSONObject body) {
        LinearLayout box = panel(LinearLayout.VERTICAL);
        box.setPadding(dp(8), dp(8), dp(8), dp(8));
        box.addView(textView("Corpo físico", 13, COL_TEXT));

        final int btype = body.optInt("btype", 1);
        final float mass = (float) body.optDouble("mass", 1);
        final float friction = (float) body.optDouble("friction", 0.2);
        final float restitution =
                (float) body.optDouble("restitution", 0);
        final boolean gravOn = body.optInt("gravOn", 1) == 1;

        box.addView(textView("Tipo de movimento", 11, COL_TEXT_DIM));
        LinearLayout tRow = new LinearLayout(activity);
        tRow.setOrientation(LinearLayout.HORIZONTAL);
        final String[] names = {"Estático", "Rígido", "Cinemático"};
        for (int t = 0; t < 3; t++) {
            Button b = settingsButton(names[t]);
            if (t == btype) b.setTextColor(0xFFC93434); // realce VYGO
            final int type = t;
            b.setOnClickListener(v -> EditorJni.setBodyType(id, type));
            tRow.addView(b, hor(1));
        }
        box.addView(tRow);

        box.addView(textView("Massa", 11, COL_TEXT_DIM));
        final EditText eMass = numericField(mass);
        box.addView(eMass);
        box.addView(textView("Atrito (0 gelo..1 cola)", 11, COL_TEXT_DIM));
        final EditText eFric = numericField(friction);
        box.addView(eFric);
        box.addView(textView("Ressalto (0 morto..1 elástico)", 11,
                COL_TEXT_DIM));
        final EditText eRest = numericField(restitution);
        box.addView(eRest);
        final Button grav = settingsButton(gravOn
                ? "Gravidade: ligada" : "Gravidade: desligada");
        box.addView(grav);

        // aplica LOGO ao perder o foco (mesma política dos outros campos)
        final Runnable apply = () -> {
            boolean go = grav.getText().toString().contains("ligada");
            EditorJni.setBody(id,
                    Math.max(0.01f, parseFloat(eMass, mass)),
                    clamp01(parseFloat(eFric, friction)),
                    clamp01(parseFloat(eRest, restitution)),
                    go);
        };
        for (EditText e : new EditText[]{eMass, eFric, eRest})
            e.setOnFocusChangeListener((v, hasFocus) -> {
                if (!hasFocus) apply.run();
            });
        // a gravidade alterna directamente no toque (botão)
        final boolean[] gravState = {gravOn};
        grav.setOnClickListener(v -> {
            gravState[0] = !gravState[0];
            grav.setText(gravState[0] ? "Gravidade: ligada"
                    : "Gravidade: desligada");
            EditorJni.setBody(id,
                    Math.max(0.01f, parseFloat(eMass, mass)),
                    clamp01(parseFloat(eFric, friction)),
                    clamp01(parseFloat(eRest, restitution)),
                    gravState[0]);
        });
        inspContent.addView(box);
    }

    /** B2: picker rápido de cores (paleta escura VYGO + cores vivas). */
    private void showColorPicker(View anchor, java.util.function.IntConsumer pick) {
        final int[] palette = {
                0xFFFFFFFF, 0xFFFFE9A8, 0xFFFFB74D, 0xFFEF9A9A, 0xFFC93434,
                0xFFF06292, 0xFFBA68C8, 0xFF9575CD, 0xFF64B5F6, 0xFF4DD0E1,
                0xFF81C784, 0xFFAED581, 0xFFFFD54F, 0xFFA1887F, 0xFFE0E0E0,
                0xFF9E9E9E};
        LinearLayout box = panel(LinearLayout.VERTICAL);
        box.setPadding(dp(12), dp(12), dp(12), dp(12));
        box.addView(textView("Cor da luz", 13, COL_TEXT));
        LinearLayout grid = new LinearLayout(activity);
        grid.setOrientation(LinearLayout.VERTICAL);
        for (int r = 0; r < 4; r++) {
            LinearLayout row = new LinearLayout(activity);
            row.setOrientation(LinearLayout.HORIZONTAL);
            for (int c = 0; c < 4; c++) {
                final int color = palette[r * 4 + c];
                View sw = new View(activity);
                android.graphics.drawable.GradientDrawable d =
                        new android.graphics.drawable.GradientDrawable();
                d.setColor(color);
                d.setCornerRadius(dp(8));
                sw.setBackground(d);
                sw.setOnClickListener(v -> {
                    pick.accept(color);
                    dismissActivePopover();
                });
                row.addView(sw, new LinearLayout.LayoutParams(0, dp(44), 1f));
            }
            grid.addView(row, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT));
        }
        box.addView(grid);
        showPopover(box);
    }

    /** Linha X Y Z com teclado numérico; grava ao perder o foco. */
    private LinearLayout trsRow(long id, float[] p, float[] r, float[] s,
                                int which) {
        LinearLayout row = new LinearLayout(activity);
        row.setOrientation(LinearLayout.HORIZONTAL);
        float[] src = (which == 0) ? p : (which == 1) ? r : s;
        for (int i = 0; i < 3; i++) {
            EditText e = numericField(src[i]);
            e.setOnFocusChangeListener((v, hasFocus) -> {
                if (!hasFocus) applyTrs(id, row, p, r, s, which);
            });
            e.setImeOptions(EditorInfo.IME_ACTION_NEXT);
            row.addView(e, hor(1));
        }
        return row;
    }

    private void applyTrs(long id, LinearLayout row, float[] p, float[] r,
                          float[] s, int which) {
        float px = p[0], py = p[1], pz = p[2];
        float rx = r[0], ry = r[1], rz = r[2];
        float sx = s[0], sy = s[1], sz = s[2];
        EditText x = (EditText) row.getChildAt(0);
        EditText y = (EditText) row.getChildAt(1);
        EditText z = (EditText) row.getChildAt(2);
        if (which == 0) {
            px = parseFloat(x, p[0]); py = parseFloat(y, p[1]);
            pz = parseFloat(z, p[2]);
        } else if (which == 1) {
            rx = parseFloat(x, r[0]); ry = parseFloat(y, r[1]);
            rz = parseFloat(z, r[2]);
        } else {
            sx = parseFloat(x, s[0]); sy = parseFloat(y, s[1]);
            sz = parseFloat(z, s[2]);
        }
        EditorJni.setTransform(id, px, py, pz, rx, ry, rz, sx, sy, sz);
    }

    // ------------------------------------------------- folha inferior

    /** FIX 7: cabeçalho compacto (36dp): [pegar|Terminal|Assets  ...  Filtro Limpar X] */
    private LinearLayout buildBottomSheet() {
        LinearLayout sheet = panel(LinearLayout.VERTICAL);

        // FIX 7: UMA linha compacta — pega de arrasto (à esquerda) +
        // abas (à esquerda, após a pega) + filtro/limpar + FECHAR (X)
        LinearLayout head = new LinearLayout(activity);
        head.setOrientation(LinearLayout.HORIZONTAL);
        head.setGravity(Gravity.CENTER_VERTICAL);
        head.setPadding(dp(4), 0, dp(4), 0);
        head.setBackgroundColor(COL_PANEL_HI);

        // pega de arrasto (altura ajustável por gesto) — FIX do
        // "quadrado cinzento": era uma View com GradientDrawable cheio
        // (COL_TEXT_DIM) que se lia como um botão sem função. Agora é
        // um ícone de grip (2 traços, como o ic_menu) — ícone real,
        // alvo táctil mantido (28x28).
        ImageView handle = new ImageView(activity);
        handle.setImageDrawable(VectorIcons.get(activity, "drag_handle"));
        handle.setColorFilter(COL_TEXT_DIM);
        handle.setOnTouchListener(new View.OnTouchListener() {
            float startY = 0;
            int startH = 0;
            @Override public boolean onTouch(View v, MotionEvent e) {
                switch (e.getActionMasked()) {
                    case MotionEvent.ACTION_DOWN:
                        startY = e.getRawY();
                        startH = dp(bottomSheetDp);
                        return true;
                    case MotionEvent.ACTION_MOVE:
                        int h = (int) (startH + (startY - e.getRawY()));
                        // FIX 7: default <metade do ecrã; arrastável
                        // 80..(45% da altura actual) dp
                        int maxDp = (int) ((root.getHeight()
                                / Math.max(1, density)) * 0.45f);
                        bottomSheetDp = Math.max(80,
                                Math.min(Math.max(80, maxDp),
                                        (int) (h / Math.max(1, density))));
                        applyPanelSizes();
                        return true;
                    default:
                        saveLayout();
                        return true;
                }
            }
        });
        head.addView(handle, new LinearLayout.LayoutParams(dp(28), dp(28)));

        // abas à ESQUERDA (compactas, sem peso igual — wrap)
        Button bTerm = tabButton("Terminal", () -> setBottomTab(0, false));
        Button bAssets = tabButton("Assets", () -> setBottomTab(1, false));
        head.addView(bTerm, new LinearLayout.LayoutParams(
                dp(84), ViewGroup.LayoutParams.MATCH_PARENT));
        head.addView(bAssets, new LinearLayout.LayoutParams(
                dp(76), ViewGroup.LayoutParams.MATCH_PARENT));

        // espaço flexível
        View gap = new View(activity);
        head.addView(gap, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.MATCH_PARENT, 1f));

        Button filter = tabButton("Filtro", () -> {
            termFilter = (termFilter + 1) % 3;
            toast(termFilter == 0 ? "Terminal: tudo"
                    : termFilter == 1 ? "Terminal: avisos e erros"
                    : "Terminal: só erros");
        });
        Button copy = tabButton("Copiar", () -> {
            StringBuilder sb = new StringBuilder();
            for (int i = 0; i < terminalList.getChildCount(); i++) {
                View c = terminalList.getChildAt(i);
                if (c instanceof TextView)
                    sb.append(((TextView) c).getText()).append('\n');
            }
            android.content.ClipboardManager cm =
                    (android.content.ClipboardManager) activity
                            .getSystemService(Context.CLIPBOARD_SERVICE);
            if (cm != null) {
                cm.setPrimaryClip(android.content.ClipData.newPlainText(
                        "VYGO terminal", sb.toString()));
                toast("Terminal copiado");
            }
        });
        Button clear = tabButton("Limpar", () -> EditorJni.clearTerminal());
        head.addView(filter, new LinearLayout.LayoutParams(
                dp(64), ViewGroup.LayoutParams.MATCH_PARENT));
        head.addView(copy, new LinearLayout.LayoutParams(
                dp(66), ViewGroup.LayoutParams.MATCH_PARENT));
        head.addView(clear, new LinearLayout.LayoutParams(
                dp(70), ViewGroup.LayoutParams.MATCH_PARENT));

        // FIX 7: botão FECHAR visível (X vermelho) à direita
        ImageView closeBtn = new ImageView(activity);
        closeBtn.setImageDrawable(VectorIcons.get(activity, "close"));
        closeBtn.setColorFilter(COL_ACCENT);
        closeBtn.setPadding(dp(8), dp(8), dp(8), dp(8));
        closeBtn.setOnClickListener(v -> setBottomTab(-1, false));
        head.addView(closeBtn, new LinearLayout.LayoutParams(
                dp(40), ViewGroup.LayoutParams.MATCH_PARENT));

        sheet.addView(head, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(36)));

        // conteúdo com scroll (terminal OU assets, um de cada vez)
        termScroller = new ScrollView(activity);
        terminalList = new LinearLayout(activity);
        terminalList.setOrientation(LinearLayout.VERTICAL);
        termScroller.addView(terminalList, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        assetsList = new LinearLayout(activity);
        assetsList.setOrientation(LinearLayout.VERTICAL);
        sheet.addView(termScroller, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        return sheet;
    }

    private Button tabButton(String label, Runnable action) {
        Button b = new Button(activity);
        b.setText(label);
        b.setTextColor(COL_TEXT);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        b.setAllCaps(false);
        b.setSingleLine(true);
        b.setPadding(dp(6), 0, dp(6), 0);
        b.setBackgroundColor(COL_PANEL);
        b.setOnClickListener(v -> action.run());
        return b;
    }

    // ---------------------------------------------------- centro (overlay)

    private View buildViewportOverlay() {
        FrameLayout overlay = new FrameLayout(activity);
        // NOTA: o overlay NÃO é clickable — os toques passam para o
        // SDLSurface (viewport Vulkan) por baixo. Só os botões/labels
        // abaixo consomem os seus próprios toques.

        // FASE 4 (bloco 4): barra do MODO JOGO — pausar/parar/terminal
        // por cima da viewport (a jogar, o resto da UI esconde-se).
        playBar = new LinearLayout(activity);
        playBar.setOrientation(LinearLayout.HORIZONTAL);
        playBar.setBackgroundColor(0xCC1E2127); // painel semi-transparente
        playBar.setPadding(dp(6), dp(4), dp(6), dp(4));
        ImageView pauseBtn = iconToggleButton("pause", b -> EditorJni.pausePlay());
        pauseBtn.setId(View.generateViewId());
        playBtnPauseId = pauseBtn.getId();
        playBar.addView(pauseBtn, sized(dp(46), dp(42)));
        ImageView stopBtn = iconToggleButton("stop", b -> EditorJni.stopPlay());
        stopBtn.setId(View.generateViewId());
        playBtnStopId = stopBtn.getId();
        playBar.addView(stopBtn, sized(dp(46), dp(42)));
        ImageView termBtn = iconToggleButton("terminal", b -> setBottomTab(0, true));
        termBtn.setId(View.generateViewId());
        playBtnTermId = termBtn.getId();
        playBar.addView(termBtn, sized(dp(46), dp(42)));
        playBar.setVisibility(View.GONE); // só quando playMode != 0
        FrameLayout.LayoutParams pp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        pp.setMargins(0, dp(6), 0, 0);
        overlay.addView(playBar, pp);

        // contador de objectos (canto superior esquerdo)
        countLabel = textView("0 objectos", 12, COL_TEXT_DIM);
        FrameLayout.LayoutParams cp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.TOP | Gravity.START);
        cp.setMargins(dp(10), dp(8), 0, 0);
        overlay.addView(countLabel, cp);

        // FIX 6 + P6: Foco/Vista + Orbitar/Pan/Zoom COMPACTOS num canto —
        // uma faixa VERTICAL de botões pequenos (40dp) no canto inferior
        // direito; antes eram duas linhas de botões 48dp que ocupavam
        // ~200dp de largura num ecrã 800x360 e tapavam a viewport.
        LinearLayout camCol = new LinearLayout(activity);
        camCol.setOrientation(LinearLayout.VERTICAL);
        navBtnIds = new int[3];
        camCol.addView(camSmallButton("Foco", () -> {
            boolean hasSelection = false;
            try {
                hasSelection = new JSONObject(EditorJni.inspector())
                        .optLong("id", 0) != 0;
            } catch (Exception ignored) { }
            if (hasSelection) EditorJni.focus();
            else toast("Foco: nada seleccionado — toca num objecto primeiro");
        }));
        camCol.addView(camSmallButton("Vista", () -> EditorJni.resetView()));
        String[] labels = {"Orb", "Pan", "Zoom"};
        for (int i = 0; i < 3; i++) {
            final int idx = i;
            Button b = camSmallButton(labels[i], () -> EditorJni.setCameraNav(idx));
            b.setId(View.generateViewId());
            navBtnIds[i] = b.getId();
            camCol.addView(b);
        }
        FrameLayout.LayoutParams bp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.BOTTOM | Gravity.END);
        bp.setMargins(0, 0, dp(6), dp(6));
        overlay.addView(camCol, bp);
        return overlay;
    }

    private int[] navBtnIds = new int[0];

    /** P5/P6: botão de câmara MUITO COMPACTO (32dp, pill com cantos
     *  arredondados e borda) — canto do ecrã, quase não come a viewport.
     *  Nota: alvo abaixo dos 48dp recomendados para toque PRINCIPAL;
     *  são controlos secundários de câmara (o arrasto da viewport é o
     *  meio principal) e o pedido foi 'mais pequenos'. */
    private Button camSmallButton(String label, Runnable r) {
        Button b = new Button(activity);
        b.setText(label);
        b.setTextColor(COL_TEXT);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 9);
        b.setAllCaps(false);
        android.graphics.drawable.GradientDrawable pill =
                new android.graphics.drawable.GradientDrawable();
        pill.setColor(COL_PANEL);
        pill.setCornerRadius(dp(16));
        pill.setStroke(dp(1), COL_PANEL_HI);
        b.setBackground(pill);
        b.setSingleLine(true);
        b.setPadding(dp(8), 0, dp(8), 0);
        b.setMinHeight(dp(32));
        b.setMinimumHeight(dp(32));
        b.setOnClickListener(v -> r.run());
        return b;
    }

    // ============================================================ refresh

    // A2: assinaturas do último refresh — só reconstrói a view quando os
    // DADOS mudaram. Antes: hierarquia/terminal refeitos a cada 100ms,
    // destruindo views durante toque/scroll/toque longo (o clique era
    // "comido" pela reconstrução). Um toque selecciona de forma fiável.
    private String lastStateJson = "";
    private String lastHierarchyJson = "";
    private String lastTerminalText = "";
    private int lastTermFilterShown = -1;

    /** Chamado pela Activity ~10 Hz: actualiza a UI com o snapshot. */
    public void refresh() {
        if (root == null) return;
        try {
            JSONObject st = new JSONObject(EditorJni.state());
            // A2: diff do estado — labels/botões só quando muda (barato:
            // setText idempotente custa layout; o diff evita-o)
            String stRaw = st.toString();
            boolean stateChanged = !stRaw.equals(lastStateJson);
            if (stateChanged)
            {
                lastStateJson = stRaw;
                dirtyMark.setText(st.optInt("dirty", 0) == 1 ? "● por guardar" : "");
                countLabel.setText(st.optInt("count", 0) + " objectos");
                // FIX 5: nome REAL do projecto e da cena (snapshot JNI)
                String proj = st.optString("project", "—");
                String scene = st.optString("scene", "—");
                if (!proj.isEmpty() && !scene.isEmpty())
                    projectLabel.setText(proj + " / " + scene);
                btnUndo.setEnabled(st.optInt("canUndo", 0) == 1);
                btnRedo.setEnabled(st.optInt("canRedo", 0) == 1);
                int tool = st.optInt("tool", 0);
                for (int i = 0; i < 4; i++)
                    highlightTool(toolButtonIds[i], i == tool);
                int space = st.optInt("space", 0);
                highlightNav(spaceBtnId, space == 1);
                highlightNav(snapBtnId, st.optInt("snapOn", 0) == 1);
                int nav = st.optInt("nav", 0);
                for (int i = 0; i < navBtnIds.length; i++)
                    highlightNav(navBtnIds[i], i == nav);
                // FASE 4 (bloco 3): colisores visíveis (sync núcleo -> UI)
                collidersOn = st.optInt("colliders", 1) == 1;
                // FASE 4 (bloco 4): modo play — ecrã inteiro quando muda
                final int pm = st.optInt("playMode", 0);
                if (pm != playMode)
                {
                    playMode = pm;
                    applyPanelSizes();
                }
                if (playBar != null)
                {
                    highlightIconButton(playBtnPauseId, playMode == 2);
                }
                // P6: estado dos toggles de painel (activo = acento)
                updateToggleStates();
            }

            refreshHierarchy();
            refreshInspector();
            refreshBottom();
            refreshImportResult();
        } catch (Exception ignored) {
            // snapshot incompleto durante o arranque — o próximo poll repõe
        }
    }

    // B2: o ERRO REAL do import (motivo do importador cgltf/V3D) chega
    // pelo poll do importResult — antes ninguém o lia e o utilizador só
    // via "Importado" (ou silêncio) mesmo quando o import falhava.
    private String lastImportShown = null;

    private void refreshImportResult() {
        try {
            String r = EditorJni.importResult();
            if (r == null) return;
            if (lastImportShown == null) { // valor inicial: não anunciar
                lastImportShown = r;
                return;
            }
            if (r.equals(lastImportShown)) return;
            lastImportShown = r;
            if (r.startsWith("ok"))
                toast("Importado com sucesso (ver Assets)");
            else
                toast("Importação falhou: " + r);
        } catch (Exception ignored) { }
    }

    private void refreshHierarchy() {
        // A2: só reconstrói quando a árvore mudou (ids/nomes/selecção).
        // A hierarquia serializada inclui "sel" — a selecção acompanha.
        String raw;
        try {
            raw = EditorJni.hierarchy();
        } catch (Exception e) { return; }
        if (raw == null || raw.equals(lastHierarchyJson)) return;
        lastHierarchyJson = raw;
        hierList.removeAllViews();
        try {
            JSONObject h = new JSONObject(raw);
            JSONArray objs = h.optJSONArray("objects");
            if (objs == null || objs.length() == 0) {
                hierList.addView(textView("(cena vazia — toca no + vermelho "
                        + "acima)", 12, COL_TEXT_DIM));
                return;
            }
            for (int i = 0; i < objs.length(); i++)
                addHierarchyRow(hierList, objs.optJSONObject(i), 0);
        } catch (Exception ignored) { }
    }

    private long lastInspectorId = -1;
    private String lastInspectorJson = "";

    private void refreshInspector() {
        try {
            JSONObject obj = new JSONObject(EditorJni.inspector());
            long id = obj.optLong("id", 0);
            String raw = obj.toString();
            if (id == lastInspectorId && raw.equals(lastInspectorJson))
                return; // sem mudanças: não roubar o foco dos campos
            lastInspectorId = id;
            lastInspectorJson = raw;
            buildInspectorContent(obj.has("id") ? obj : null);
        } catch (Exception ignored) { }
    }

    private String lastAssetsRaw = null; // P6: diff da lista de assets
    // (null = AINDA NÃO construída: o cabeçalho com o botão Importar
    //  tem de ser montado UMA vez mesmo com a lista VAZIA)

    private void refreshBottom() {
        if (bottomTab < 0) return;
        // FIX (alternar Terminal/Assets): o teste de parente era feito
        // SEMPRE sobre o terminalList — como o terminalList nasce
        // anexado ao termScroller, 'host != termScroller' era sempre
        // FALSO e a assetsList NUNCA era anexada: com a aba Assets
        // seleccionada continuava a ver-se o terminal. O teste corre
        // agora sobre o CONTENTE da aba ACTIVA.
        ViewGroup content = bottomTab == 1 ? assetsList : terminalList;
        if (content.getParent() != termScroller) {
            termScroller.removeAllViews();
            termScroller.addView(content, new ViewGroup.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT));
            if (bottomTab == 1)
                lastAssetsRaw = null; // força rebuild ao montar assets
        }
        // actualizar a lista da aba ACTIVA (assets: o import SAF
        // acrescenta ficheiros com a folha aberta; terminal: novos
        // registos do núcleo).
        if (bottomTab == 1) refreshAssets();
        else refreshTerminal();
    }

    private void refreshTerminal() {
        String term;
        try { term = EditorJni.terminal(); }
        catch (Exception e) { return; }
        // A2: diff — só reconstrói a lista quando o texto (ou o filtro
        // visível) mudou; o auto-scroll deixa de "roubar" o scroll do
        // utilizador a cada 100ms quando nada há de novo.
        if (term == null) term = "";
        if (term.equals(lastTerminalText) && termFilter == lastTermFilterShown)
            return;
        lastTerminalText = term;
        lastTermFilterShown = termFilter;
        terminalList.removeAllViews();
        if (term.isEmpty()) {
            terminalList.addView(textView("(sem registos)", 12, COL_TEXT_DIM));
            return;
        }
        String[] lines = term.split("\n");
        int shown = 0;
        int start = 0; // B10: TODAS as linhas do ring (antes cortava a 100)
        for (int i = start; i < lines.length; i++) {
            String l = lines[i];
            if (termFilter == 1 && !(l.startsWith("AVISO") || l.startsWith("ERRO")
                    || l.startsWith("CRIT"))) continue;
            if (termFilter == 2 && !(l.startsWith("ERRO") || l.startsWith("CRIT")))
                continue;
            terminalList.addView(textView(l, 11, lineColor(l)));
            ++shown;
        }
        if (shown == 0)
            terminalList.addView(textView("(sem registos no filtro)", 12,
                    COL_TEXT_DIM));
        // B10: auto-scroll SÓ quando o utilizador já está no fundo —
        // novos registos não roubam o scroll de quem está a ler acima
        boolean atBottom = termScroller.getChildCount() == 0 ||
                (termScroller.getScrollY()
                        + termScroller.getHeight()
                        >= terminalList.getHeight() - dp(24));
        if (atBottom)
            termScroller.post(() -> termScroller.fullScroll(View.FOCUS_DOWN));
    }

    private void refreshAssets() {
        // P6: diff — só reconstrói quando a lista do projecto MUDOU (o
        // import SAF acrescenta entradas; sem isto a lista estava
        // congelada ou reconstruía a cada 100ms roubando os toques).
        // P1 (botão Importar ausente): o diff usa null como "nunca
        // construída" — com a lista VAZIA o diff anterior ("") fazia
        // return ANTES de montar o cabeçalho, e o botão Importar não
        // existia. O cabeçalho (botão + nota) monta SEMPRE na 1.ª vez;
        // a lista de entradas é que segue o diff.
        String raw;
        try { raw = EditorJni.getAssets(); }
        catch (Exception e) { return; }
        if (raw == null) raw = "";
        if (raw.equals(lastAssetsRaw)) return;
        lastAssetsRaw = raw;
        assetsList.removeAllViews();
        // FIX 7: compacto — botão de importar + nota numa linha só
        LinearLayout head = new LinearLayout(activity);
        head.setOrientation(LinearLayout.HORIZONTAL);
        head.setGravity(Gravity.CENTER_VERTICAL);
        Button imp = new Button(activity);
        // P5: era "Importar (SAF)" — "SAF" é jargão de sistema; o
        // utilizador escolhe um FICHEIRO, o mecanismo é irrelevante.
        imp.setText("Importar ficheiro");
        imp.setTextColor(COL_TEXT);
        imp.setBackgroundColor(COL_PANEL);
        imp.setSingleLine(true);
        imp.setAllCaps(false);
        imp.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        imp.setPadding(dp(10), 0, dp(10), 0);
        imp.setMinimumHeight(dp(36));
        imp.setOnClickListener(v -> cb.onImportGlb());
        head.addView(imp, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        TextView note = textView(
                "Modelos, imagens e áudio — entram nos assets do projecto",
                10, COL_TEXT_DIM);
        note.setPadding(dp(10), 0, 0, 0);
        head.addView(note, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        assetsList.addView(head);

        // B3: lista dos assets DO PROJECTO (núcleo): modelos, imagens e
        // áudio com metadata; imagem abre PRÉVIA, áudio REPRODUZ (núcleo)
        // P6: raw já veio do diff em cima (uma chamada só por mudança)
        // P1: lista vazia => mensagem visível (o botão Importar já está
        // no cabeçalho — nunca fica a folha vazia sem ação disponível)
        try {
            if (raw.isEmpty())
                assetsList.addView(textView(
                        "(sem assets no projecto — usa Importar)",
                        12, COL_TEXT_DIM));
            else
                for (String line : raw.split("\n")) {
                    String[] f = line.split("\\|");
                    if (f.length < 4) continue;
                    final String path = f[0];
                    final int kind = Integer.parseInt(f[1]);
                    final String meta = f[2];
                    LinearLayout row = new LinearLayout(activity);
                    row.setOrientation(LinearLayout.HORIZONTAL);
                    row.setGravity(Gravity.CENTER_VERTICAL);
                    row.setMinimumHeight(dp(44));
                    String mark = kind == 0 ? "◆ modelo"
                            : kind == 1 ? "◆ imagem" : "◆ áudio";
                    TextView icon = textView(mark, 11,
                            kind == 1 ? Color.parseColor("#EFC36B")
                                      : kind == 2 ? Color.parseColor("#81C784")
                                      : COL_TEXT_DIM);
                    row.addView(icon, new LinearLayout.LayoutParams(
                            dp(64), ViewGroup.LayoutParams.WRAP_CONTENT));
                    TextView nm = textView(
                            path.contains("/") ? path.substring(path.lastIndexOf('/') + 1) : path,
                            12, COL_TEXT);
                    row.addView(nm, new LinearLayout.LayoutParams(
                            0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
                    if (!meta.isEmpty()) {
                        TextView mt = textView(meta, 10, COL_TEXT_DIM);
                        row.addView(mt, new LinearLayout.LayoutParams(
                                ViewGroup.LayoutParams.WRAP_CONTENT,
                                ViewGroup.LayoutParams.WRAP_CONTENT));
                    }
                    if (kind == 1) { // pré-visualizar
                        Button pv = new Button(activity);
                        pv.setText("Prévia");
                        pv.setTextColor(COL_TEXT);
                        pv.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10);
                        pv.setAllCaps(false);
                        pv.setBackgroundColor(COL_PANEL_HI);
                        pv.setOnClickListener(v -> showImagePreview(path));
                        row.addView(pv);
                    } else if (kind == 2) { // reproduzir/parar
                        Button pl = new Button(activity);
                        pl.setText("Reproduzir");
                        pl.setTextColor(COL_TEXT);
                        pl.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10);
                        pl.setAllCaps(false);
                        pl.setBackgroundColor(COL_PANEL_HI);
                        pl.setOnClickListener(v -> {
                            if (playingAudio != null && playingAudio.equals(path)) {
                                EditorJni.stopAudio();
                                playingAudio = null;
                                pl.setText("Reproduzir");
                            } else {
                                EditorJni.playAudio(path);
                                playingAudio = path;
                                pl.setText("Parar");
                            }
                        });
                        row.addView(pl);
                    }
                    assetsList.addView(row, new LinearLayout.LayoutParams(
                            ViewGroup.LayoutParams.MATCH_PARENT,
                            ViewGroup.LayoutParams.WRAP_CONTENT));
                }
        } catch (Exception ignored) { }
    }

    private String playingAudio = null;

    /** B3: pré-visualização de imagem (decode nativo do Android). */
    private void showImagePreview(String relPath) {
        try {
            String root = EditorJni.getCurrentProjectRoot();
            if (root == null || root.isEmpty()) return;
            java.io.File f = new java.io.File(root, relPath);
            android.graphics.Bitmap bmp =
                    android.graphics.BitmapFactory.decodeFile(f.getAbsolutePath());
            LinearLayout box = panel(LinearLayout.VERTICAL);
            box.setPadding(dp(12), dp(10), dp(12), dp(10));
            box.addView(textView(f.getName(), 12, COL_TEXT));
            ImageView img = new ImageView(activity);
            img.setImageBitmap(bmp);
            img.setScaleType(ImageView.ScaleType.FIT_CENTER);
            box.addView(img, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
            Button close = settingsButton("Fechar");
            close.setOnClickListener(v -> dismissActivePopover());
            box.addView(close);
            showPopover(box);
        } catch (Exception e) {
            toast("Prévia falhou: " + e);
        }
    }

    private int lineColor(String line) {
        if (line.startsWith("ERRO") || line.startsWith("CRIT"))
            return Color.parseColor("#F26D6D");
        if (line.startsWith("AVISO"))
            return Color.parseColor("#EFC36B");
        return COL_TEXT_DIM;
    }

    // ============================================================ helpers

    private LinearLayout panel(int orientation) {
        LinearLayout p = new LinearLayout(activity);
        p.setOrientation(orientation);
        p.setBackground(new ColorDrawable(COL_PANEL));
        // painéis CONSOMEM os toques (mesmo em áreas vazias): nada chega
        // à viewport por trás (requisito "toques nos painéis não chegam
        // à viewport")
        p.setClickable(true);
        return p;
    }

    private TextView textView(String text, float sp, int color) {
        TextView t = new TextView(activity);
        t.setText(text);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(color);
        return t;
    }

    private TextView sectionLabel(String s) {
        TextView t = textView(s, 12, COL_ACCENT);
        t.setPadding(0, dp(8), 0, dp(2));
        return t;
    }

    private TextView compRow(String label) {
        return textView("• " + label, 12, COL_TEXT);
    }

    /** Ícone vectorial próprio (sem emojis) — VectorIcons desenha shapes. */
    private ImageView iconButton(String icon, View.OnClickListener l) {
        ImageView b = new ImageView(activity);
        b.setImageDrawable(VectorIcons.get(activity, icon));
        b.setColorFilter(COL_TEXT_DIM);
        b.setPadding(dp(12), dp(12), dp(12), dp(12));
        b.setMinimumWidth(dp(48));
        b.setMinimumHeight(dp(48));
        b.setOnClickListener(l);
        return b;
    }

    private ImageView iconToggleButton(String icon, View.OnClickListener l) {
        return iconButton(icon, l);
    }

    private Button iconTextButton(String icon, String label, Runnable r) {
        Button b = new Button(activity);
        b.setText(label);
        b.setTextColor(COL_TEXT);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        b.setAllCaps(false);
        b.setBackgroundColor(COL_PANEL);
        b.setSingleLine(true);           // FIX 4: "Refazer" nunca parte
        b.setPadding(dp(6), 0, dp(6), 0);
        // FIX 1: ícone real à esquerda do texto
        android.graphics.drawable.Drawable ic =
                VectorIcons.get(activity, icon);
        if (ic != null) {
            ic = ic.mutate();
            ic.setBounds(0, 0, dp(14), dp(14));
            b.setCompoundDrawables(ic, null, null, null);
            b.setCompoundDrawablePadding(dp(4));
        }
        b.setOnClickListener(v -> r.run());
        return b;
    }

    private void highlightTool(int viewId, boolean active) {
        View v = root.findViewById(viewId);
        if (v instanceof LinearLayout) {
            // FIX 1: botão composto (ícone+nome) — fundo vermelho + texto
            // branco quando activo
            v.setBackgroundColor(active ? COL_ACCENT : Color.TRANSPARENT);
            for (int i = 0; i < ((LinearLayout) v).getChildCount(); i++) {
                View c = ((LinearLayout) v).getChildAt(i);
                if (c instanceof ImageView)
                    ((ImageView) c).setColorFilter(active
                            ? Color.WHITE : COL_TEXT_DIM);
                else if (c instanceof TextView)
                    ((TextView) c).setTextColor(active
                            ? Color.WHITE : COL_TEXT_DIM);
            }
        }
    }

    private void highlightNav(int viewId, boolean active) {
        View v = root.findViewById(viewId);
        if (v instanceof LinearLayout) {
            for (int i = 0; i < ((LinearLayout) v).getChildCount(); i++) {
                View c = ((LinearLayout) v).getChildAt(i);
                if (c instanceof ImageView)
                    ((ImageView) c).setColorFilter(active
                            ? COL_ACCENT : COL_TEXT_DIM);
                else if (c instanceof TextView)
                    ((TextView) c).setTextColor(active
                            ? COL_ACCENT : COL_TEXT_DIM);
            }
        }
    }

    private EditText numericField(float value) {
        EditText e = new EditText(activity);
        // Locale.US: o ponto decimal é sempre '.' (em pt-PT o teclado
        // insere vírgula e Float.parseFloat falharia)
        e.setText(String.format(Locale.US, "%.2f", value));
        e.setTextColor(COL_TEXT);
        e.setInputType(InputType.TYPE_CLASS_NUMBER
                | InputType.TYPE_NUMBER_FLAG_DECIMAL
                | InputType.TYPE_NUMBER_FLAG_SIGNED);
        e.setImeOptions(EditorInfo.IME_ACTION_DONE);
        e.setSingleLine();
        return e;
    }

    private float parseFloat(EditText e, float def) {
        try {
            return Float.parseFloat(e.getText().toString()
                    .replace(',', '.'));
        } catch (Exception ex) {
            return def;
        }
    }

    private float[] parseSnap() {
        try {
            JSONObject st = new JSONObject(EditorJni.state());
            return new float[]{
                    (float) st.optDouble("snapPos", 0.5),
                    (float) st.optDouble("snapRot", 15),
                    (float) st.optDouble("snapScale", 0.25)};
        } catch (Exception e) {
            return new float[]{0.5f, 15f, 0.25f};
        }
    }

    private int parseSpace() {
        try {
            return new JSONObject(EditorJni.state()).optInt("space", 0);
        } catch (Exception e) { return 0; }
    }

    private int parseSnapOn() {
        try {
            return new JSONObject(EditorJni.state()).optInt("snapOn", 0);
        } catch (Exception e) { return 0; }
    }

    private List<String[]> parseCatalog() {
        List<String[]> out = new ArrayList<>();
        String raw = EditorJni.objectCatalog();
        if (raw == null) return out;
        for (String line : raw.split("\n")) {
            String[] parts = line.split("\\|");
            // A7/B1: [id, nome, categoria, ícone] — o ícone vem na 4ª
            // coluna (o JNI já o emite; antes só se liam 3 colunas)
            if (parts.length >= 4)
                out.add(new String[]{parts[0], parts[1], parts[2], parts[3]});
            else if (parts.length == 3)
                out.add(new String[]{parts[0], parts[1], parts[2], "empty"});
        }
        return out;
    }

    private float[] jsonArrayFloats(JSONArray a, float d0, float d1, float d2) {
        float[] out = {d0, d1, d2};
        if (a != null)
            for (int i = 0; i < 3 && i < a.length(); i++)
                out[i] = (float) a.optDouble(i, out[i]);
        return out;
    }

    private LinearLayout.LayoutParams sized(int w, int h) {
        return new LinearLayout.LayoutParams(w, h);
    }

    private LinearLayout.LayoutParams hor(float weight) {
        return new LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, weight);
    }

    private void toast(String msg) {
        Toast.makeText(activity, msg, Toast.LENGTH_SHORT).show();
    }

    // ================================================== popovers (rename/snap)

    private PopupWindow activePopover;

    private void showPopover(View content) {
        dismissActivePopover();
        activePopover = new PopupWindow(content, dp(280),
                ViewGroup.LayoutParams.WRAP_CONTENT, true);
        activePopover.setBackgroundDrawable(new ColorDrawable(COL_PANEL));
        activePopover.setOutsideTouchable(true);
        activePopover.showAtLocation(root, Gravity.CENTER, 0, 0);
    }

    private void dismissActivePopover() {
        if (activePopover != null) {
            activePopover.dismiss();
            activePopover = null;
        }
    }

    // ================================================== disposição gravada

    private static final String PREFS = "vygo_layout";

    private void saveLayout() {
        activity.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
                .edit()
                .putBoolean("hierOpen", hierOpen)
                .putBoolean("inspOpen", inspOpen)
                .putInt("bottomTab", bottomTab)
                .putInt("bottomSheetDp", bottomSheetDp)
                .apply();
    }

    private void loadLayout() {
        SharedPreferences p =
                activity.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        hierOpen = p.getBoolean("hierOpen", true);
        inspOpen = p.getBoolean("inspOpen", true);
        bottomTab = p.getInt("bottomTab", -1);
        // FIX 7: migrar valores antigos (>metade) para o novo default
        bottomSheetDp = Math.min(110, p.getInt("bottomSheetDp", 110));
    }
}
