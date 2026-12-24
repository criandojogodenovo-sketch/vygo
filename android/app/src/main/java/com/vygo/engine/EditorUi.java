package com.vygo.engine;

import android.app.Activity;
import android.content.Context;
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
        LinearLayout topBar = buildTopBar();

        // linha do meio: [esquerda][hierarquia][viewport][inspector]
        LinearLayout midRow = new LinearLayout(activity);
        midRow.setOrientation(LinearLayout.HORIZONTAL);

        ScrollView leftScroll = new ScrollView(activity);
        leftScroll.setBackgroundColor(COL_PANEL);
        leftScroll.setFillViewport(true);
        leftScroll.addView(buildLeftBar(), new ViewGroup.LayoutParams(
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

        bar.addView(iconToggleButton("hier", b -> {
            hierOpen = !hierOpen;
            applyPanelSizes();
            saveLayout();
        }), sized(dp(46), ViewGroup.LayoutParams.MATCH_PARENT));
        bar.addView(iconToggleButton("assets", b -> setBottomTab(1, true)),
                sized(dp(46), ViewGroup.LayoutParams.MATCH_PARENT));
        bar.addView(iconToggleButton("terminal", b -> setBottomTab(0, true)),
                sized(dp(46), ViewGroup.LayoutParams.MATCH_PARENT));
        bar.addView(iconToggleButton("inspector", b -> {
            inspOpen = !inspOpen;
            applyPanelSizes();
            saveLayout();
        }), sized(dp(46), ViewGroup.LayoutParams.MATCH_PARENT));
        return bar;
    }

    private TextView projectLabel;

    private void showMainMenu(View anchor) {
        PopupMenu pm = new PopupMenu(activity, anchor);
        pm.getMenu().add("Novo projecto");
        pm.getMenu().add("Abrir projecto");
        pm.getMenu().add("Gravar na pasta (SAF)");
        pm.getMenu().add("Pasta de projectos");
        pm.getMenu().add("Definições (snap)");
        pm.getMenu().add("Repor disposição");
        pm.setOnMenuItemClickListener(item -> {
            String t = String.valueOf(item.getTitle());
            if (t.startsWith("Novo")) cb.onNewProject();
            else if (t.startsWith("Abrir")) cb.onOpenProject();
            else if (t.startsWith("Gravar")) cb.onSaveToSaf();
            else if (t.startsWith("Pasta")) cb.onProjectsFolder();
            else if (t.startsWith("Definições")) showSnapDialog(anchor);
            else if (t.startsWith("Repor")) resetLayout();
            return true;
        });
        pm.show();
    }

    private void showSnapDialog(View anchor) {
        float[] snap = parseSnap();
        LinearLayout box = panel(LinearLayout.VERTICAL);
        box.setPadding(dp(16), dp(12), dp(16), dp(12));
        box.addView(textView("Passo de posição", 12, COL_TEXT_DIM));
        final EditText ePos = numericField(snap[0]);
        box.addView(ePos);
        box.addView(textView("Passo de rotação (graus)", 12, COL_TEXT_DIM));
        final EditText eRot = numericField(snap[1]);
        box.addView(eRot);
        box.addView(textView("Passo de escala", 12, COL_TEXT_DIM));
        final EditText eScl = numericField(snap[2]);
        box.addView(eScl);
        Button ok = new Button(activity);
        ok.setText("Aplicar");
        ok.setOnClickListener(v -> {
            EditorJni.setSnapValues(parseFloat(ePos, 0.5f),
                    parseFloat(eRot, 15f), parseFloat(eScl, 0.25f));
            dismissActivePopover();
        });
        box.addView(ok);
        showPopover(box);
    }

    private void resetLayout() {
        hierOpen = true; inspOpen = true; bottomTab = -1; bottomSheetDp = 110;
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
        String[] tools = {"select", "move", "rotate", "scale"};
        String[] toolNames = {"Escolher", "Mover", "Rodar", "Escalar"};
        for (int i = 0; i < tools.length; i++) {
            final int idx = i;
            LinearLayout b = toolButton(tools[i], toolNames[i],
                    v -> EditorJni.setTool(idx));
            b.setId(View.generateViewId());
            toolButtonIds[i] = b.getId();
            bar.addView(b, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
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
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        // Snap: toque alterna; toque LONGO abre os valores
        LinearLayout snapBtn = toolButton("snap", "Snap", v -> {
            int on = parseSnapOn();
            EditorJni.toggleSnap(on == 0);
        });
        snapBtn.setOnLongClickListener(v -> { showSnapDialog(v); return true; });
        snapBtn.setId(View.generateViewId());
        snapBtnId = snapBtn.getId();
        bar.addView(snapBtn, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        return bar;
    }

    private void applyPanelSizes() {
        if (hierPanel != null) {
            hierPanel.getLayoutParams().width = hierOpen ? dp(180) : 0;
            hierPanel.requestLayout();
        }
        if (inspPanel != null) {
            inspPanel.getLayoutParams().width = inspOpen ? dp(232) : 0;
            inspPanel.requestLayout();
        }
        if (bottomSheet != null) {
            bottomSheet.getLayoutParams().height =
                    bottomTab >= 0 ? dp(bottomSheetDp) : 0;
            bottomSheet.requestLayout();
        }
    }

    private void setBottomTab(int tab, boolean toggleIfSame) {
        if (bottomTab == tab && toggleIfSame) bottomTab = -1;
        else bottomTab = tab;
        applyPanelSizes();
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

    private void showAddMenu(View anchor) {
        PopupMenu pm = new PopupMenu(activity, anchor);
        final List<String[]> catalog = parseCatalog();
        String lastCat = null;
        for (String[] e : catalog) {
            if (lastCat != null && !e[2].equals(lastCat))
                pm.getMenu().add("— " + e[2]);
            lastCat = e[2];
            pm.getMenu().add(e[1]);
        }
        pm.setOnMenuItemClickListener(item -> {
            String t = String.valueOf(item.getTitle());
            if (t.startsWith("—")) return true; // cabeçalho de categoria
            for (int i = 0; i < catalog.size(); i++)
                if (catalog.get(i)[1].contentEquals(t)) {
                    EditorJni.createObject(i);
                    return true;
                }
            return false;
        });
        pm.show();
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

    /** Reconstrói o inspector a partir do snapshot JSON. */
    private void buildInspectorContent(JSONObject obj) {
        inspContent.removeAllViews();
        if (obj == null || !obj.has("id")) {
            inspContent.addView(textView("(nada seleccionado)", 13,
                    COL_TEXT_DIM));
            return;
        }
        final long id = obj.optLong("id", 0);

        // nome (editável, grava no Done)
        final EditText name = new EditText(activity);
        name.setText(obj.optString("name", "?"));
        name.setTextColor(COL_TEXT);
        name.setSingleLine();
        name.setImeOptions(EditorInfo.IME_ACTION_DONE);
        name.setOnEditorActionListener((v, action, ev) -> {
            if (action == EditorInfo.IME_ACTION_DONE) {
                String n = name.getText().toString().trim();
                if (!n.isEmpty()) EditorJni.rename(id, n);
                return true;
            }
            return false;
        });
        inspContent.addView(name, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));

        // TRS: 3 grupos x 3 campos com teclado numérico
        final float[] p = jsonArrayFloats(obj.optJSONArray("pos"), 0, 0, 0);
        final float[] r = jsonArrayFloats(obj.optJSONArray("rot"), 0, 0, 0);
        final float[] s = jsonArrayFloats(obj.optJSONArray("scale"), 1, 1, 1);
        inspContent.addView(sectionLabel("Posição"));
        inspContent.addView(trsRow(id, p, r, s, 0));
        inspContent.addView(sectionLabel("Rotação (graus)"));
        inspContent.addView(trsRow(id, p, r, s, 1));
        inspContent.addView(sectionLabel("Escala"));
        inspContent.addView(trsRow(id, p, r, s, 2));

        // componentes
        inspContent.addView(sectionLabel("Componentes"));
        JSONArray comps = obj.optJSONArray("comps");
        if (comps != null) {
            for (int i = 0; i < comps.length(); i++) {
                JSONObject c = comps.optJSONObject(i);
                String type = c != null ? c.optString("type", "") : "";
                if (type.equals("mesh"))
                    inspContent.addView(compRow("Malha (renderer)"));
                else if (type.equals("camera"))
                    inspContent.addView(compRow("Câmara"));
                else if (type.equals("light"))
                    addLightSection(id, c);
            }
        }
        Button addComp = new Button(activity);
        addComp.setText("+ Componente");
        addComp.setOnClickListener(v ->
                toast("Catálogo de componentes: em desenvolvimento"));
        addComp.setMinimumHeight(dp(48));
        inspContent.addView(addComp, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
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

        // cor: 3 campos numéricos 0..1
        box.addView(textView("Cor (R G B)", 11, COL_TEXT_DIM));
        final EditText eR = numericField(col[0]);
        final EditText eG = numericField(col[1]);
        final EditText eB = numericField(col[2]);
        LinearLayout cRow = new LinearLayout(activity);
        cRow.setOrientation(LinearLayout.HORIZONTAL);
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

        Button apply = new Button(activity);
        apply.setText("Aplicar luz");
        apply.setMinimumHeight(dp(48));
        final EditText fRange = eRange, fOuter = eOuter, fInner = eInner;
        apply.setOnClickListener(v -> {
            float defRange = (ltype == 0) ? 10 : range;
            EditorJni.setLight(id,
                    parseFloat(eR, col[0]), parseFloat(eG, col[1]),
                    parseFloat(eB, col[2]), parseFloat(eI, intensity),
                    fRange != null ? parseFloat(fRange, range) : defRange,
                    fOuter != null ? parseFloat(fOuter, outer) : outer,
                    fInner != null ? parseFloat(fInner, inner) : inner);
        });
        box.addView(apply);

        Button toggle = new Button(activity);
        toggle.setText(on ? "Desactivar" : "Activar");
        toggle.setMinimumHeight(dp(48));
        toggle.setOnClickListener(v -> EditorJni.toggleLightEnabled(id));
        box.addView(toggle);
        inspContent.addView(box);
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

        // pega de arrasto (altura ajustável por gesto) — 28x28 no início
        View handle = new View(activity);
        android.graphics.drawable.GradientDrawable hd =
                new android.graphics.drawable.GradientDrawable();
        hd.setColor(COL_TEXT_DIM);
        hd.setCornerRadius(dp(2));
        handle.setBackground(hd);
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
        Button clear = tabButton("Limpar", () -> EditorJni.clearTerminal());
        head.addView(filter, new LinearLayout.LayoutParams(
                dp(72), ViewGroup.LayoutParams.MATCH_PARENT));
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

        // contador de objectos (canto superior esquerdo)
        countLabel = textView("0 objectos", 12, COL_TEXT_DIM);
        FrameLayout.LayoutParams cp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.TOP | Gravity.START);
        cp.setMargins(dp(10), dp(8), 0, 0);
        overlay.addView(countLabel, cp);

        // FIX 6: Foco/Vista PEQUENOS no canto INFERIOR DIREITO (antes:
        // caixa grande no topo a tapar o 3D). Pill compacto 32dp.
        LinearLayout btns = new LinearLayout(activity);
        btns.setOrientation(LinearLayout.HORIZONTAL);
        btns.addView(smallButton("Foco", () -> EditorJni.focus()));
        btns.addView(smallButton("Vista", () -> EditorJni.resetView()));
        FrameLayout.LayoutParams bp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.BOTTOM | Gravity.END);
        bp.setMargins(0, 0, dp(10), dp(10));
        overlay.addView(btns, bp);
        return overlay;
    }

    private Button smallButton(String label, Runnable r) {
        Button b = new Button(activity);
        b.setText(label);
        b.setTextColor(COL_TEXT);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        b.setAllCaps(false);
        b.setBackgroundColor(COL_PANEL);
        b.setSingleLine(true);
        b.setPadding(dp(10), 0, dp(10), 0);
        b.setMinHeight(dp(32));
        b.setMinimumHeight(dp(32));
        b.setOnClickListener(v -> r.run());
        return b;
    }

    // ============================================================ refresh

    /** Chamado pela Activity ~10 Hz: actualiza a UI com o snapshot. */
    public void refresh() {
        if (root == null) return;
        try {
            JSONObject st = new JSONObject(EditorJni.state());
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

            refreshHierarchy();
            refreshInspector();
            refreshBottom();
        } catch (Exception ignored) {
            // snapshot incompleto durante o arranque — o próximo poll repõe
        }
    }

    private void refreshHierarchy() {
        hierList.removeAllViews();
        try {
            JSONObject h = new JSONObject(EditorJni.hierarchy());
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
            buildInspectorContent(obj);
        } catch (Exception ignored) { }
    }

    private void refreshBottom() {
        if (bottomTab < 0) return;
        ViewGroup host = (ViewGroup) terminalList.getParent();
        if (bottomTab == 1) {
            if (host != termScroller) return; // já é assets?
            termScroller.removeAllViews();
            termScroller.addView(assetsList, new ViewGroup.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT));
            refreshAssets();
        } else {
            if (host != termScroller) { // mostrar terminal de novo
                termScroller.removeAllViews();
                termScroller.addView(terminalList, new ViewGroup.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.WRAP_CONTENT));
            }
            refreshTerminal();
        }
    }

    private void refreshTerminal() {
        terminalList.removeAllViews();
        String term = EditorJni.terminal();
        if (term == null || term.isEmpty()) {
            terminalList.addView(textView("(sem registos)", 12, COL_TEXT_DIM));
            return;
        }
        String[] lines = term.split("\n");
        int shown = 0;
        int start = Math.max(0, lines.length - 100);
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
        // auto-scroll para o fim (registo mais recente visível)
        termScroller.post(() -> termScroller.fullScroll(View.FOCUS_DOWN));
    }

    private void refreshAssets() {
        assetsList.removeAllViews();
        // FIX 7: compacto — botão de importar + nota numa linha só,
        // log/actividade do separador fica visível por baixo
        LinearLayout head = new LinearLayout(activity);
        head.setOrientation(LinearLayout.HORIZONTAL);
        head.setGravity(Gravity.CENTER_VERTICAL);
        Button imp = new Button(activity);
        imp.setText("Importar GLB (SAF)");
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
                "Importados ficam em Assets/Imported", 10, COL_TEXT_DIM);
        note.setPadding(dp(10), 0, 0, 0);
        head.addView(note, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        assetsList.addView(head);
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
            if (parts.length >= 3)
                out.add(new String[]{parts[0], parts[1], parts[2]});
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
