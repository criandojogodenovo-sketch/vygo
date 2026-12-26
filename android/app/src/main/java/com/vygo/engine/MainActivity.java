package com.vygo.engine;

import android.content.Intent;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.content.pm.ActivityInfo;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.provider.DocumentsContract;
import androidx.documentfile.provider.DocumentFile;
import org.libsdl.app.SDLActivity;

/**
 * VYGO Editor — activity principal.
 * ETAPA 2: a UI do editor é ANDROID VIEWS NATIVAS (EditorUi) por cima
 * da viewport Vulkan do SDL — NO Android não se desenha Dear ImGui.
 * A SDLActivity continua a fornecer a surface Vulkan e o input; a UI
 * Java consome a camada de comandos (EditorJni -> EditorCommands).
 */
public class MainActivity extends SDLActivity {
    private static final int REQ_OPEN_PROJECT_DIR = 7001;
    private static final int REQ_IMPORT_MODEL = 7002;
    private static final int REQ_MANAGE_STORAGE = 7003;

    private EditorUi editorUi;
    private Handler uiPoll;
    private android.widget.FrameLayout projectPickerLayer; // C1
    private boolean pickerDismissed = false; // C1: 1ª escolha feita

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        // ecrã ligado durante edição; sem bloqueio acidental
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

        // M9/A1 + ETAPA 2: LANDSCAPE permanente (só horizontal)
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);

        // FIX 2 (teste em telemóvel): ecrã inteiro IMERSIVO — esconde a
        // barra de estado e a barra de gestos (antes ficavam visíveis e
        // a app não era full-screen). Reaplicado no onResume (alguns
        // regressos de background fazem reset ao modo).
        applyImmersiveFullscreen();

        // ---- bloco 8: captura de crash ---------------------------------
        // (a) excepções Java não tratadas -> ficheiro na mesma pasta que
        //     o nativo usa (Crashes/), delegando depois no handler do
        //     sistema (a app morre como crash, não como saída limpa);
        installJavaCrashHandler();
        // (b) aviso no arranque seguinte a um fecho inesperado
        //     (ApplicationExitInfo no Android 11+; ficheiros nas versões
        //     anteriores). Marca o INÍCIO desta sessão (relógio de parede
        //     — o ApplicationExitInfo usa wall clock).
        getSharedPreferences("vygo", MODE_PRIVATE).edit()
                .putLong("lastLaunchStartMs", java.lang.System.currentTimeMillis())
                .apply();

        // ETAPA 2: UI nativa por cima da surface do SDL (a view raiz
        // da SDLActivity é o mLayout com o SDLSurface; adicionamos a
        // UI do editor POR CIMA, sem a substituir)
        editorUi = new EditorUi(this, new EditorUi.Callbacks() {
            @Override public void onImportGlb() { pickModelFile(); }
            @Override public void onNewProject() { newProject(); }
            @Override public void onOpenProject() { openProject(); }
            @Override public void onSaveToSaf() { saveProjectToSaf(); }
            @Override public void onProjectsFolder() { pickProjectsFolder(); }
            @Override public void onSettings() { editorUi.showSettings(); }
        });
        ViewGroup sdlContent = (ViewGroup) getContentView();
        android.widget.FrameLayout.LayoutParams lp =
                new android.widget.FrameLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.MATCH_PARENT);
        View uiRoot = editorUi.build();
        sdlContent.addView(uiRoot, lp);

        // A6 (ecrã inteiro): o conteúdo já se estende ao recorte
        // (shortEdges), mas as barras do sistema continuam LÁ — sem
        // compensar os insets, a topbar/toolbar ficavam POR BAIXO do
        // estado/cutout e a folha inferior sob a barra de gestos: eram
        // as "margens à esquerda, em cima e em baixo". Padding nos
        // insets + fundo do tema até às bordas = ecrã usado por
        // inteiro, nada tapado.
        applyInsetsPadding(uiRoot);

        // C1: ecrã INICIAL de projectos (tipo Godot) por cima de tudo.
        // Escolher/criar/abrir projecto ANTES de editar; a pasta é a
        // que o utilizador escolher (SAF) e cada projecto fica lá com
        // cena, assets e scripts dentro. Não apaga projectos existentes.
        showProjectPicker();

        // poll do snapshot nativo (~10 Hz; leve — strings pequenas)
        uiPoll = new Handler(Looper.getMainLooper());
    }

    // ==================================================== C1: projectos

    /**
     * C1: ecrã inicial de projectos. Lista os projectos da pasta SAF
     * escolhida (Projects/<nome> com project.vygo), com botões Novo e
     * Abrir (Abrir = escolher OUTRA pasta/refresh). Toque num projecto
     * abre-o (copia para a pasta da app e troca pelo núcleo partilhado).
     */
    private void showProjectPicker() {
        if (projectPickerLayer != null) return; // já visível

        projectPickerLayer = new android.widget.FrameLayout(this);
        projectPickerLayer.setBackgroundColor(
                android.graphics.Color.parseColor("#EE15171B"));

        android.widget.LinearLayout box =
                new android.widget.LinearLayout(this);
        box.setOrientation(android.widget.LinearLayout.VERTICAL);
        box.setPadding(dp(20), dp(16), dp(20), dp(16));
        box.setBackgroundDrawable(makePanelBackground());

        android.widget.TextView title = new android.widget.TextView(this);
        title.setText("VYGO — Projectos");
        title.setTextColor(android.graphics.Color.parseColor("#E5E7EB"));
        title.setTextSize(17);
        box.addView(title);

        android.widget.TextView sub = new android.widget.TextView(this);
        sub.setText(pickerFolderLabel());
        sub.setTextColor(android.graphics.Color.parseColor("#8B90A0"));
        sub.setTextSize(11);
        sub.setPadding(0, dp(2), 0, dp(8));
        box.addView(sub);

        // lista de projectos (scroll)
        android.widget.ScrollView scroll = new android.widget.ScrollView(this);
        final android.widget.LinearLayout list =
                new android.widget.LinearLayout(this);
        list.setOrientation(android.widget.LinearLayout.VERTICAL);
        scroll.addView(list, new android.view.ViewGroup.LayoutParams(
                android.view.ViewGroup.LayoutParams.MATCH_PARENT,
                android.view.ViewGroup.LayoutParams.WRAP_CONTENT));
        box.addView(scroll, new android.widget.LinearLayout.LayoutParams(
                android.view.ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        // acções: [Novo] [Abrir]
        android.widget.LinearLayout actions =
                new android.widget.LinearLayout(this);
        actions.setOrientation(android.widget.LinearLayout.HORIZONTAL);
        android.widget.Button novo = pickerButton("Novo projecto");
        novo.setOnClickListener(v -> {
            dismissProjectPicker();
            newProject();
        });
        android.widget.Button abrir = pickerButton("Abrir (escolher pasta)");
        abrir.setOnClickListener(v -> {
            dismissProjectPicker();
            pickProjectsFolder();
        });
        actions.addView(novo, new android.widget.LinearLayout.LayoutParams(
                0, android.view.ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        actions.addView(abrir, new android.widget.LinearLayout.LayoutParams(
                0, android.view.ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        box.addView(actions);

        // aviso de acesso total (C1: MANAGE_EXTERNAL_STORAGE)
        if (android.os.Build.VERSION.SDK_INT >= 30 &&
                !android.os.Environment.isExternalStorageManager()) {
            android.widget.Button grant = pickerButton(
                    "Autorizar acesso a todos os ficheiros");
            grant.setOnClickListener(v -> {
                try {
                    Intent i = new Intent(
                            android.provider.Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                            android.net.Uri.parse("package:" + getPackageName()));
                    startActivityForResult(i, REQ_MANAGE_STORAGE);
                } catch (Exception e) {
                    Intent i2 = new Intent(
                            android.provider.Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION);
                    startActivityForResult(i2, REQ_MANAGE_STORAGE);
                }
            });
            box.addView(grant);
        }

        // preencher a lista (SAF; com acesso total usa ficheiros directos)
        fillProjectList(list);

        projectPickerLayer.addView(box, new android.widget.FrameLayout.LayoutParams(
                android.view.ViewGroup.LayoutParams.WRAP_CONTENT,
                android.view.ViewGroup.LayoutParams.MATCH_PARENT));
        android.widget.FrameLayout.LayoutParams lp2 =
                new android.widget.FrameLayout.LayoutParams(
                        android.view.ViewGroup.LayoutParams.WRAP_CONTENT,
                        android.view.ViewGroup.LayoutParams.MATCH_PARENT);
        lp2.width = (int) (getResources().getDisplayMetrics().widthPixels * 0.62f);
        lp2.gravity = android.view.Gravity.CENTER;
        projectPickerLayer.removeAllViews();
        projectPickerLayer.addView(box, lp2);
        ((ViewGroup) getContentView()).addView(projectPickerLayer,
                new android.widget.FrameLayout.LayoutParams(
                        android.view.ViewGroup.LayoutParams.MATCH_PARENT,
                        android.view.ViewGroup.LayoutParams.MATCH_PARENT));
    }

    private String pickerFolderLabel() {
        Uri t = treeUri();
        if (t != null) return "Pasta: " + t.getLastPathSegment()
                + "  (toca para abrir, Novo para criar)";
        return "Sem pasta escolhida — usa Abrir para escolher a pasta de "
                + "projectos";
    }

    private android.widget.Button pickerButton(String label) {
        android.widget.Button b = new android.widget.Button(this);
        b.setText(label);
        b.setTextColor(android.graphics.Color.parseColor("#E5E7EB"));
        b.setTextSize(12);
        b.setAllCaps(false);
        b.setBackgroundColor(android.graphics.Color.parseColor("#262932"));
        b.setMinimumHeight(dp(48));
        b.setMinHeight(dp(48));
        b.setPadding(dp(8), 0, dp(8), 0);
        return b;
    }

    private android.graphics.drawable.Drawable makePanelBackground() {
        android.graphics.drawable.GradientDrawable d =
                new android.graphics.drawable.GradientDrawable();
        d.setColor(android.graphics.Color.parseColor("#1E2127"));
        d.setCornerRadius(dp(10));
        d.setStroke(dp(1), android.graphics.Color.parseColor("#262932"));
        return d;
    }

    private int dp(float v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    /** C1: preenche a lista com os projectos encontrados (SAF/directo). */
    private void fillProjectList(final android.widget.LinearLayout list) {
        list.removeAllViews();
        java.util.List<String> names = new java.util.ArrayList<>();
        java.util.List<String> relDirs = new java.util.ArrayList<>();
        // 1) acesso total concedido: /storage/emulated/0/<pasta>/Projects
        if (android.os.Build.VERSION.SDK_INT >= 30 &&
                android.os.Environment.isExternalStorageManager()) {
            java.io.File root = android.os.Environment
                    .getExternalStorageDirectory();
            java.io.File[] roots = {new java.io.File(root, "VYGO/Projects"),
                                    new java.io.File(root, "Projects"),
                                    root};
            for (java.io.File r : roots) {
                java.io.File[] ds = r.listFiles(
                        f -> f.isDirectory() &&
                             new java.io.File(f, "project.vygo").exists());
                if (ds == null) continue;
                for (java.io.File d : ds) {
                    if (!names.contains(d.getName())) {
                        names.add(d.getName());
                        relDirs.add(d.getAbsolutePath());
                    }
                }
                if (!names.isEmpty()) break;
            }
        }
        // 2) SAF: pasta escolhida
        if (names.isEmpty() && treeUri() != null) {
            try {
                DocumentFile root = DocumentFile.fromTreeUri(this, treeUri());
                DocumentFile projects = (root == null) ? null
                        : root.findFile("Projects");
                if (projects != null)
                    for (DocumentFile d : projects.listFiles())
                        if (d != null && d.isDirectory() &&
                                d.findFile("project.vygo") != null) {
                            names.add(d.getName() == null ? "?" : d.getName());
                            relDirs.add("Projects/" + d.getName());
                        }
            } catch (Exception e) {
                android.util.Log.w("VYGO", "listar projectos SAF: " + e);
            }
        }
        // 3) últimos recurso: projectos na pasta da app (já abertos antes)
        if (names.isEmpty()) {
            String appRoot = new java.io.File(nativeGetFilesRoot())
                    .getParentFile().getAbsolutePath();
            java.io.File[] ds = new java.io.File(appRoot).listFiles(
                    f -> f.isDirectory() &&
                         new java.io.File(f, "project.vygo").exists());
            if (ds != null)
                for (java.io.File d : ds) {
                    names.add(d.getName());
                    relDirs.add(d.getAbsolutePath());
                }
        }

        if (names.isEmpty()) {
            android.widget.TextView empty = new android.widget.TextView(this);
            empty.setText("(sem projectos — cria um com Novo projecto)");
            empty.setTextColor(android.graphics.Color.parseColor("#8B90A0"));
            empty.setTextSize(12);
            empty.setPadding(0, dp(10), 0, dp(10));
            list.addView(empty);
            return;
        }
        for (int i = 0; i < names.size(); i++) {
            final String name = names.get(i);
            final String rel = relDirs.get(i);
            android.widget.LinearLayout row =
                    new android.widget.LinearLayout(this);
            row.setOrientation(android.widget.LinearLayout.VERTICAL);
            row.setMinimumHeight(dp(56));
            row.setPadding(dp(10), dp(6), dp(10), dp(6));
            row.setBackgroundDrawable(makePanelBackground());
            android.widget.TextView nm = new android.widget.TextView(this);
            nm.setText(name);
            nm.setTextColor(android.graphics.Color.parseColor("#E5E7EB"));
            nm.setTextSize(14);
            row.addView(nm);
            android.widget.TextView path = new android.widget.TextView(this);
            path.setText(rel.length() > 46 ? rel.substring(0, 46) + "…" : rel);
            path.setTextColor(android.graphics.Color.parseColor("#8B90A0"));
            path.setTextSize(10);
            row.addView(path);
            row.setOnClickListener(v -> {
                dismissProjectPicker();
                openProjectByPath(rel, name);
            });
            list.addView(row, new android.widget.LinearLayout.LayoutParams(
                    android.view.ViewGroup.LayoutParams.MATCH_PARENT,
                    android.view.ViewGroup.LayoutParams.WRAP_CONTENT));
        }
    }

    private void dismissProjectPicker() {
        if (projectPickerLayer != null) {
            ((ViewGroup) projectPickerLayer.getParent())
                    .removeView(projectPickerLayer);
            projectPickerLayer = null;
        }
    }

    /** C1: refresca o ecrã de projectos (após permissão/alterações). */
    private void showProjectPickerRefresh() {
        dismissProjectPicker();
        showProjectPicker();
    }

    /**
     * C1: abre o projecto pelo caminho (acesso total) — copia para a
     * pasta da app e troca pelo núcleo partilhado (mesma via do SAF).
     */
    private void openProjectByPath(String pathOrRel, String name) {
        if (pathOrRel.startsWith("/")) {
            // acesso total: caminho directo — copiar para a pasta da app
            java.io.File src = new java.io.File(pathOrRel);
            String appRoot = new java.io.File(nativeGetFilesRoot())
                    .getParentFile().getAbsolutePath();
            java.io.File dst = new java.io.File(appRoot, name);
            try {
                copyDir(src, dst);
            } catch (Exception e) {
                android.util.Log.w("VYGO", "copiar projecto: " + e);
                toast("Falha ao copiar: " + e);
                return;
            }
            EditorJni.switchProject(dst.getAbsolutePath(), 0);
            toastResult("abrir " + name, EditorJni.projectSwitchResult());
        } else {
            openProjectInApp(pathOrRel, name);
        }
    }

    /** Cópia recursiva (projecto inteiro: cenas, assets, scripts). */
    private void copyDir(java.io.File src, java.io.File dst) throws Exception {
        if (src.isDirectory()) {
            if (!dst.exists() && !dst.mkdirs())
                throw new Exception("mkdir " + dst);
            java.io.File[] es = src.listFiles();
            if (es != null)
                for (java.io.File e : es)
                    copyDir(e, new java.io.File(dst, e.getName()));
        } else if (src.isFile()) {
            dst.getParentFile().mkdirs();
            try (java.io.InputStream is = new java.io.FileInputStream(src);
                 java.io.OutputStream os =
                         new java.io.FileOutputStream(dst)) {
                byte[] buf = new byte[8192];
                int n;
                while ((n = is.read(buf)) > 0) os.write(buf, 0, n);
            }
        }
    }

    /**
     * A6: aplica padding dos insets do sistema (cutout/status/nav) à
     * raiz da UI do editor. O fundo fica a cargo do tema (windowBackground
     * #15171B) — sem faixas. Reaplicado quando os insets mudam (rotação
     * 180° do sensorLandscape, teclado, gestos).
     */
    private void applyInsetsPadding(final View uiRoot) {
        getWindow().getDecorView().setOnApplyWindowInsetsListener(
                (v, insets) -> {
                    android.graphics.Insets sys =
                            insets.getInsets(android.view.WindowInsets.Type.systemBars()
                                    | android.view.WindowInsets.Type.displayCutout());
                    uiRoot.setPadding(sys.left, sys.top, sys.right, sys.bottom);
                    return insets;
                });
        // força a entrega inicial dos insets (listener só dispara em mudança)
        if (android.os.Build.VERSION.SDK_INT >= 30)
            getWindow().getDecorView().requestApplyInsets();
    }

    @Override
    protected void onResume() {
        super.onResume();
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
        applyImmersiveFullscreen(); // FIX 2: reaplicar (reset ao voltar)
        startUiPoll();
        // bloco 8: avisar de um fecho inesperado na sessão anterior (uma
        // vez por processo; depois do nativo estar vivo para detalhes)
        if (!crashWarningShown) {
            crashWarningShown = true;
            warnIfLastExitWasCrash();
        }
    }

    // ============================================== bloco 8: crash capture

    /** Pasta PRIVADA da app usada pelo núcleo (nativeGetAppFilesRoot) —
     *  os relatórios (nativos e Java) vivem em <dir>/Crashes. */
    public java.io.File crashesDir() {
        try {
            java.io.File dir = new java.io.File(nativeGetAppFilesRoot(), "Crashes");
            if (!dir.exists()) dir.mkdirs();
            return dir;
        } catch (Exception e) {
            return new java.io.File(getFilesDir(), "Crashes");
        }
    }

    /** Excepções Java não tratadas -> ficheiro crash_java_*.txt na mesma
     *  pasta dos crashes nativos. Depois delega no handler anterior (a
     *  morte continua a ser um crash para o sistema). */
    private void installJavaCrashHandler() {
        final Thread.UncaughtExceptionHandler prior =
                Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, throwable) -> {
            try {
                java.io.File dir = crashesDir();
                String stamp = new java.text.SimpleDateFormat(
                        "yyyyMMdd_HHmmss", java.util.Locale.US)
                        .format(new java.util.Date());
                java.io.File f = new java.io.File(dir, "crash_java_" + stamp + ".txt");
                try (java.io.PrintWriter w = new java.io.PrintWriter(
                        new java.io.OutputStreamWriter(
                                new java.io.FileOutputStream(f), "UTF-8"))) {
                    w.println("VYGO CRASH REPORT (Java)");
                    w.println("Data: " + new java.text.SimpleDateFormat(
                            "yyyy-MM-dd HH:mm:ss 'UTC'", java.util.Locale.US)
                            .format(new java.util.Date()));
                    w.println("Thread: " + thread.getName());
                    w.println("Causa: excepcao Java nao tratada");
                    w.println("Mensagem: " + throwable);
                    w.println("Stack:");
                    throwable.printStackTrace(w);
                }
                android.util.Log.e("VYGO", "crash Java gravado: " + f, throwable);
            } catch (Throwable ignored) {
                // best effort: nunca impedir o handler do sistema
            }
            if (prior != null) prior.uncaughtException(thread, throwable);
        });
    }

    /**
     * Bloco 8: "após um fecho inesperado, avisar no arranque seguinte".
     * Android 11+ usa ApplicationExitInfo (razão REAL do sistema);
     * antes disso, compara a data do crash mais recente com o arranque
     * anterior. O aviso abre directo o ecrã de capturas (Definições).
     */
    private boolean crashWarningShown = false; // aviso de fecho: 1x/processo

    private void warnIfLastExitWasCrash() {
        runOnUiThread(() -> {
            String reason = null;
            final long lastLaunch = getSharedPreferences("vygo", MODE_PRIVATE)
                    .getLong("lastLaunchStartMs", 0L);
            try {
                if (android.os.Build.VERSION.SDK_INT >= 30) {
                    android.app.ActivityManager am = (android.app.ActivityManager)
                            getSystemService(ACTIVITY_SERVICE);
                    java.util.List<android.app.ApplicationExitInfo> exits =
                            (am == null) ? null
                                    : am.getHistoricalProcessExitReasons(
                                            getPackageName(), 0, 1);
                    if (exits != null && !exits.isEmpty()) {
                        android.app.ApplicationExitInfo info = exits.get(0);
                        // só interessa se aconteceu DEPOIS do arranque anterior
                        if (info.getTimestamp() >= lastLaunch) {
                            // NOTA: não existem constantes separadas para
                            // crash Java/outro — as excepções Java ficam
                            // registadas pelos ficheiros crash_java_*.txt
                            // (fallback abaixo, em TODAS as versões).
                            switch (info.getReason()) {
                                case android.app.ApplicationExitInfo.REASON_ANR:
                                    reason = "a app deixou de responder (ANR)"; break;
                                case android.app.ApplicationExitInfo.REASON_CRASH_NATIVE:
                                    reason = "crash nativo (sinal)"; break;
                                case android.app.ApplicationExitInfo.REASON_SIGNALED:
                                    reason = "morto por sinal"; break;
                                default:
                                    // descrição do sistema pode mencionar crash
                                    if (info.getDescription() != null &&
                                            info.getDescription().toString()
                                                    .toLowerCase().contains("crash"))
                                        reason = "crash";
                                    break;
                            }
                        }
                    }
                }
                if (reason == null) {
                    // fallback (API < 30 ou saída normal): ficheiro de crash
                    // mais recente depois do arranque anterior
                    java.io.File[] crashes = crashesDir().listFiles(
                            f -> f != null && f.isFile() &&
                                 f.getName().startsWith("crash_"));
                    if (crashes != null)
                        for (java.io.File f : crashes)
                            if (f.lastModified() >= lastLaunch) {
                                reason = "fecho inesperado (ver captura)";
                                break;
                            }
                }
            } catch (Exception e) {
                android.util.Log.w("VYGO", "exitInfo: " + e);
            }
            if (reason == null) return;

            final String why = reason;
            new android.app.AlertDialog.Builder(this)
                    .setTitle("Fecho inesperado")
                    .setMessage("A app fechou inesperadamente na última "
                            + "sessão.\nCausa: " + why + ".\n\nAs capturas "
                            + "estão em Definições > Capturas de crash.")
                    .setPositiveButton("Ver capturas", (d, w) ->
                            editorUi.showCrashCaptures())
                    .setNegativeButton("OK", null)
                    .show();
        });
    }

    /**
     * A7 (botão/gesto que fechava a app): o back do sistema caía no
     * onBackPressed da SDLActivity => super.onBackPressed() => finish()
     * => nativeQuit(): a app fechava "sozinha" (parecia um botão da UI
     * a fechar). O editor NÃO fecha por back: o gesto é consumido com
     * um aviso (o utilizador sai pelo gesto de recuo do sistema ou
     * pelo lançador). Para fechar mesmo: back DUAS vezes em 2s.
     */
    @Override
    public void onBackPressed() {
        long now = android.os.SystemClock.elapsedRealtime();
        if (now - lastBackPress < 2000) {
            super.onBackPressed(); // 2º back em <2s: sair mesmo
            return;
        }
        lastBackPress = now;
        android.widget.Toast.makeText(this,
                "Prime outra vez para sair do editor",
                android.widget.Toast.LENGTH_SHORT).show();
    }

    private long lastBackPress = 0;

    /**
     * FIX 2: modo imersivo (Android 11+ WindowInsetsController; fallback
     * systemUiVisibility para API < 30). Com layoutInDisplayCutoutMode=
     * shortEdges (tema/manifest) o conteúdo estende ao recorte SEM a
     * faixa preta de ~64px à direita que o telemóvel mostrava.
     */
    private void applyImmersiveFullscreen() {
        // A6: o listener de insets foi MOVido para applyInsetsPadding
        // (aplica padding real à UI do editor; antes devolvia os insets
        // sem os compensar — as margens que o telemóvel mostrava).
        if (android.os.Build.VERSION.SDK_INT >= 30) {
            final android.view.WindowInsetsController c =
                    getWindow().getInsetsController();
            if (c != null) {
                c.hide(android.view.WindowInsets.Type.statusBars()
                        | android.view.WindowInsets.Type.navigationBars());
                c.setSystemBarsBehavior(
                        android.view.WindowInsetsController
                                .BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } else {
            final View decor = getWindow().getDecorView();
            decor.setSystemUiVisibility(
                    View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                  | View.SYSTEM_UI_FLAG_FULLSCREEN
                  | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                  | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                  | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                  | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        }
    }

    @Override
    protected void onPause() {
        stopUiPoll();
        // ETAPA 2 (autosave): super.onPause() bloqueia o thread SDL
        // (nativePause) — só então gravamos por segurança. Se o Android
        // matar a app em background, a cena já está no disco ("confirma
        // se hoje a cena se perde quando o Android mata a app" — com
        // este fluxo já não se perde).
        super.onPause();
        nativeSaveNow(); // síncrono, no ficheiro antes de regressar
        saveProjectToSaf(); // P2: espelha o projecto na pasta SAF
    }

    private void startUiPoll() {
        stopUiPoll();
        uiPoll.postDelayed(new Runnable() {
            @Override public void run() {
                if (editorUi != null) editorUi.refresh();
                uiPoll.postDelayed(this, 100);
            }
        }, 100);
    }

    private void stopUiPoll() {
        if (uiPoll != null) uiPoll.removeCallbacksAndMessages(null);
    }

    @Override
    protected String[] getLibraries() {
        return new String[]{
                "vygo-editor"      // engine + editor + SDL3 (merge CMake)
        };
    }

    // ------------------------------------------------------------- menu

    /** Bloco 4: ecrã de NOVO PROJECTO — nome, pasta (lembra a última)
     *  e recusa de nomes repetidos; cria e abre pelo núcleo partilhado. */
    private void newProject() {
        View anchor = getWindow().getDecorView();
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(16), dp(12), dp(16), dp(12));
        box.setBackgroundDrawable(makePanelBackground());
        box.addView(textViewLbl("Nome do projecto"));
        final EditText nameField = new EditText(this);
        String last = getSharedPreferences("vygo", MODE_PRIVATE)
                .getString("lastProjectName", "");
        nameField.setText(last);
        nameField.setSingleLine();
        box.addView(nameField);
        box.addView(textViewLbl("Pasta (lembra a última escolhida)"));
        final TextView folderLbl = textViewLbl(pickerFolderLabel());
        box.addView(folderLbl);
        Button pickFolder = pickerButton("Escolher outra pasta");
        pickFolder.setOnClickListener(v -> {
            dismissProjectPicker();
            pendingNewProjectName = nameField.getText().toString().trim();
            pickProjectsFolder();
        });
        box.addView(pickFolder);
        Button create = pickerButton("Criar");
        create.setOnClickListener(v -> {
            String name = nameField.getText().toString().trim();
            if (name.isEmpty()) { toast("Escreve um nome para o projecto"); return; }
            if (name.contains("/") || name.contains("\\") || name.contains(":")) {
                toast("Nome inválido (sem / \\ : )"); return;
            }
            // B4: recusa nomes repetidos (app + SAF + armazenamento total)
            String dup = findDuplicateProject(name);
            if (dup != null) {
                toast("Já existe um projecto '" + name + "' (" + dup + ")");
                return;
            }
            getSharedPreferences("vygo", MODE_PRIVATE).edit()
                    .putString("lastProjectName", name).apply();
            if (newProjectDialog != null) { newProjectDialog.dismiss(); newProjectDialog = null; }
            createProjectNamed(name);
        });
        box.addView(create);
        if (newProjectDialog != null) newProjectDialog.dismiss();
        newProjectDialog = new android.app.AlertDialog.Builder(this)
                .setView(box).setNegativeButton("Cancelar", null).show();
    }

    private android.app.AlertDialog newProjectDialog;
    private String pendingNewProjectName = null;
    private TextView textViewLbl(String t) {
        TextView tv = new TextView(this);
        tv.setText(t);
        tv.setTextColor(android.graphics.Color.parseColor("#8B90A0"));
        tv.setTextSize(11);
        tv.setPadding(0, dp(6), 0, dp(2));
        return tv;
    }

    /** B4: onde já existe um projecto com este nome (null se livre). */
    private String findDuplicateProject(String name) {
        try {
            String appRoot = new java.io.File(nativeGetFilesRoot())
                    .getParentFile().getAbsolutePath();
            if (new java.io.File(appRoot, name + "/project.vygo").exists())
                return "pasta da app";
            if (android.os.Build.VERSION.SDK_INT >= 30 &&
                    android.os.Environment.isExternalStorageManager()) {
                java.io.File root = android.os.Environment
                        .getExternalStorageDirectory();
                java.io.File[] roots = {new java.io.File(root, "VYGO/Projects"),
                                        new java.io.File(root, "Projects"), root};
                for (java.io.File r : roots) {
                    if (new java.io.File(r, name + "/project.vygo").exists())
                        return r.getName();
                }
            }
            if (treeUri() != null) {
                DocumentFile root = DocumentFile.fromTreeUri(this, treeUri());
                DocumentFile projects = root == null ? null : root.findFile("Projects");
                if (projects != null && projects.findFile(name) != null)
                    return "pasta SAF";
            }
        } catch (Exception e) {
            android.util.Log.w("VYGO", "findDuplicate: " + e);
        }
        return null;
    }

    /** B4: cria o projecto com o NOME escolhido (núcleo rejeita repetidos
     *  em corrida) e abre-o. */
    private void createProjectNamed(String name) {
        String appRoot = new java.io.File(nativeGetFilesRoot())
                .getParentFile().getAbsolutePath();
        String projRoot = new java.io.File(appRoot, name).getAbsolutePath();
        // núcleo partilhado: SwitchProject cria (createIfMissing) e valida
        EditorJni.switchProject(projRoot, 1);
        String res = EditorJni.projectSwitchResult();
        toastResult("novo projecto " + name, res);
        if (treeUri() != null) {
            // espelha a estrutura na pasta SAF (visível no ecrã de projectos)
            String manifest = "{\"vygo_project\":true,\"version\":1,"
                    + "\"name\":\"" + name + "\",\"activeScene\":\"Main\","
                    + "\"scenes\":[{\"name\":\"Main\",\"path\":\"Scenes/Main.vscene\"}]}";
            safWrite("Projects/" + name + "/project.vygo", manifest);
        }
    }

    /** Novo projecto (legado, sem ecrã): cria na pasta da app. */
    private void newProjectLegacy(String name) {
        if (treeUri() == null) {
            // sem pasta SAF ainda: criar na pasta da APP (funciona já);
            // o utilizador escolhe a pasta SAF em "Pasta de projectos"
            String root = nativeGetFilesRoot();
            String projRoot = new java.io.File(
                    new java.io.File(root).getParentFile(), name)
                    .getAbsolutePath();
            EditorJni.switchProject(projRoot, 1);
            toastResult("novo projecto", EditorJni.projectSwitchResult());
            return;
        }
        // SAF: criar a estrutura na árvore e copiar para a app, depois
        // trocar (o núcleo só lê/escreve a pasta da app — camada única)
        String dir = "Projects/" + name;
        String manifest = "{\"vygo_project\":true,\"version\":1,"
                + "\"name\":\"" + name + "\",\"activeScene\":\"Main\","
                + "\"scenes\":[{\"name\":\"Main\",\"path\":\"Scenes/Main.vscene\"}]}";
        String scene = "{\"vygo_scene\":true,\"version\":1,\"name\":\"Main\","
                + "\"objects\":[],\"activeCamera\":null}";
        boolean ok = safWrite(dir + "/project.vygo", manifest)
                  & safWrite(dir + "/Scenes/Main.vscene", scene);
        if (!ok) { toast("Não foi possível criar na pasta SAF"); return; }
        openProjectInApp(dir, name);
        toastResult("novo projecto " + name, EditorJni.projectSwitchResult());
    }

    /** Abrir projecto: lista os projectos da pasta SAF (ou cria a escolha). */
    private void openProject() {
        if (treeUri() == null) {
            pickProjectsFolder(); // primeiro uso: escolher a pasta
            return;
        }
        // lista as subpastas Projects/<nome> com manifesto válido
        java.util.List<String> names = new java.util.ArrayList<>();
        try {
            DocumentFile root = DocumentFile.fromTreeUri(this, treeUri());
            DocumentFile projects = (root == null) ? null : root.findFile("Projects");
            if (projects != null)
                for (DocumentFile d : projects.listFiles())
                    if (d != null && d.isDirectory() && d.findFile("project.vygo") != null)
                        names.add(d.getName() == null ? "?" : d.getName());
        } catch (Exception e) {
            android.util.Log.w("VYGO", "listar projectos SAF: " + e);
        }
        if (names.isEmpty()) {
            toast("Sem projectos na pasta — usa Novo projecto");
            return;
        }
        final CharSequence[] items = names.toArray(new CharSequence[0]);
        new android.app.AlertDialog.Builder(this)
                .setTitle("Abrir projecto")
                .setItems(items, (d, which) -> {
                    String name = String.valueOf(items[which]);
                    openProjectInApp("Projects/" + name, name);
                    toastResult("abrir " + name, EditorJni.projectSwitchResult());
                })
                .setNegativeButton("Cancelar", null)
                .show();
    }

    /** Copia um projecto da árvore SAF para a pasta da app e troca. */
    private void openProjectInApp(String relDir, String name) {
        String appRoot = new java.io.File(nativeGetFilesRoot())
                .getParentFile().getAbsolutePath();
        java.io.File dst = new java.io.File(appRoot, name);
        try {
            // manifesto + cena (o essencial; assets importados ficam no
            // projecto SAF de origem e são copiados a pedido)
            String manifest = safRead(relDir + "/project.vygo");
            String scene = safRead(relDir + "/Scenes/Main.vscene");
            if (manifest == null || manifest.isEmpty()) {
                toast("Projecto SAF sem manifesto"); return;
            }
            new java.io.File(dst, "Scenes").mkdirs();
            writeTextFile(new java.io.File(dst, "project.vygo"), manifest);
            if (scene != null && !scene.isEmpty())
                writeTextFile(new java.io.File(dst, "Scenes/Main.vscene"), scene);
        } catch (Exception e) {
            android.util.Log.w("VYGO", "copiar projecto SAF: " + e);
            toast("Falha ao copiar: " + e);
            return;
        }
        EditorJni.switchProject(dst.getAbsolutePath(), 0);
    }

    /** P2: gravar o projecto corrente de volta para a árvore SAF. */
    private void saveProjectToSaf() {
        if (treeUri() == null) return;
        nativeSaveNow(); // cena -> pasta da app (síncrono)
        String name = currentProjectName();
        String appRoot = new java.io.File(nativeGetFilesRoot())
                .getParentFile().getAbsolutePath();
        java.io.File src = new java.io.File(appRoot, name);
        String dir = "Projects/" + name;
        String manifest = readTextFile(new java.io.File(src, "project.vygo"));
        String scene = readTextFile(new java.io.File(src, "Scenes/Main.vscene"));
        boolean ok = (manifest != null && safWrite(dir + "/project.vygo", manifest));
        if (scene != null) ok &= safWrite(dir + "/Scenes/Main.vscene", scene);
        toast(ok ? "Projecto gravado na pasta SAF" : "Falha ao gravar no SAF");
    }

    /** Nome do projecto corrente (pasta da app com manifesto mais recente). */
    private String currentProjectName() {
        String appRoot = new java.io.File(nativeGetFilesRoot())
                .getParentFile().getAbsolutePath();
        java.io.File root = new java.io.File(appRoot);
        java.io.File[] dirs = root.listFiles(
                f -> f.isDirectory() && new java.io.File(f, "project.vygo").exists());
        if (dirs == null || dirs.length == 0) return "MeuProjeto";
        java.io.File best = dirs[0];
        for (java.io.File d : dirs)
            if (d.lastModified() > best.lastModified()) best = d;
        return best.getName();
    }

    private void writeTextFile(java.io.File f, String content) throws Exception {
        try (java.io.OutputStream os = new java.io.FileOutputStream(f)) {
            os.write(content.getBytes(java.nio.charset.StandardCharsets.UTF_8));
        }
    }

    private String readTextFile(java.io.File f) {
        try (java.io.InputStream is = new java.io.FileInputStream(f)) {
            java.io.ByteArrayOutputStream bos = new java.io.ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            int n;
            while ((n = is.read(buf)) > 0) bos.write(buf, 0, n);
            return bos.toString("UTF-8");
        } catch (Exception e) { return null; }
    }

    private void toast(String msg) {
        android.widget.Toast.makeText(this, msg,
                android.widget.Toast.LENGTH_LONG).show();
    }

    private void toastResult(String what, String result) {
        toast(result != null && result.startsWith("ok")
                ? what + ": OK" : what + " falhou — " + result);
    }

    // ------------------------------------------------------------- SAF

    /** Pede ao utilizador a pasta raiz de projetos (SAF). */
    public void pickProjectsFolder() {
        runOnUiThread(() -> {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
            i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                     | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
            startActivityForResult(i, REQ_OPEN_PROJECT_DIR);
        });
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        // C1: volta das Definições de "acesso a todos os ficheiros" —
        // refresca o ecrã de projectos se ainda estiver visível
        if (requestCode == REQ_MANAGE_STORAGE) {
            if (projectPickerLayer != null) showProjectPickerRefresh();
            return;
        }
        // ETAPA 2: CANCELAR um seletor SAF não fecha a app — apenas
        // prossegue sem mudar nada (antes o fluxo seguia igual, mas o
        // toast torna o comportamento explícito ao utilizador).
        if (requestCode == REQ_OPEN_PROJECT_DIR) {
            if (resultCode == RESULT_OK && data != null) {
                Uri tree = data.getData();
                if (tree == null) return;
                int flags = Intent.FLAG_GRANT_READ_URI_PERMISSION
                          | Intent.FLAG_GRANT_WRITE_URI_PERMISSION;
                try {
                    getContentResolver().takePersistableUriPermission(tree, flags);
                } catch (SecurityException se) {
                    // algumas pastas não são persistíveis; seguem válidas nesta sessão
                }
                // P2: GUARDAR a pasta (prefs) — antes o URI escolhido
                // perdia-se ao fechar a app e o SAF nunca era usado
                getSharedPreferences("vygo", MODE_PRIVATE)
                        .edit().putString("projectsTree", tree.toString())
                        .apply();
                nativeSetProjectsTree(tree.toString());
                android.util.Log.i("VYGO", "P2: pasta de projectos SAF guardada: " + tree);
                android.widget.Toast.makeText(this,
                        "Pasta de projectos definida",
                        android.widget.Toast.LENGTH_SHORT).show();
            } else {
                android.widget.Toast.makeText(this,
                        "Cancelado — a usar a pasta actual",
                        android.widget.Toast.LENGTH_SHORT).show();
            }
            return;
        }
        // M7 FIX H / M9 A6 / C2: modelo escolhido no SAF — copiar para o
        // projecto e notificar a UI nativa (import no thread SDL).
        // C2: .gltf (texto) traz .bin + texturas AO LADO: o seletor
        // permite escolher VÁRIOS ficheiros (multi-select) e todos são
        // copiados para Assets/Imported preservando os nomes — o GLTF
        // resolve os relativos pelo diretório do próprio ficheiro.
        if (requestCode == REQ_IMPORT_MODEL) {
            if (resultCode != RESULT_OK || data == null) {
                android.widget.Toast.makeText(this,
                        "Importação cancelada", android.widget.Toast.LENGTH_SHORT).show();
                EditorJni.javaLog(2, "IMPORT",
                        "passo 1/5 escolha: CANCELADO pelo utilizador");
                return; // cancelar NÃO fecha a app
            }
            // junta o ficheiro principal + extras (clipData multi-select)
            java.util.List<android.net.Uri> docs = new java.util.ArrayList<>();
            if (data.getData() != null) docs.add(data.getData());
            if (data.getClipData() != null)
                for (int i = 0; i < data.getClipData().getItemCount(); i++) {
                    android.net.Uri u = data.getClipData().getItemAt(i).getUri();
                    if (!docs.contains(u)) docs.add(u);
                }
            if (docs.isEmpty()) {
                android.widget.Toast.makeText(this,
                        "Nenhum ficheiro escolhido", android.widget.Toast.LENGTH_SHORT).show();
                EditorJni.javaLog(2, "IMPORT",
                        "passo 1/5 escolha: nenhum ficheiro no resultado");
                return;
            }

            // P3 (import passo-a-passo no terminal): o que foi escolhido
            EditorJni.javaLog(1, "IMPORT",
                    "passo 1/5 escolha: " + docs.size() + " ficheiro(s) — "
                    + queryDisplayName(docs.get(0)));

            // P4: a cópia (ContentResolver+IO) sai da thread da UI — a UI
            // continuava responsiva mas o onActivityResult bloqueava a
            // thread que o Android usa para entregar resultados; ficheiros
            // grandes (centenas de MB) podiam ANR. A validação de tipo/
            // tamanho e a cópia correm num executor; o import ao núcleo
            // continua pelo MESMO caminho (importGlb/importAsset -> fila
            // -> thread SDL).
            final java.util.List<android.net.Uri> finalDocs = docs;
            java.util.concurrent.ExecutorService ex = importExecutor();
            ex.execute(() -> runImport(finalDocs));
        }
    }

    /** P4: executor único para a cópia do import (seriável: 2 imports
     *  seguidos não escrevem o mesmo destino ao mesmo tempo). */
    private java.util.concurrent.ExecutorService importEx = null;

    private java.util.concurrent.ExecutorService importExecutor() {
        if (importEx == null || importEx.isShutdown())
            importEx = java.util.concurrent.Executors.newSingleThreadExecutor();
        return importEx;
    }

    /** P3+P4: cópia SAF fora da thread da UI, com passos registados um a
     *  um (escolha → cópia com nome e tamanho → o núcleo regista leitura,
     *  instanciação e GPU). Ficheiros grandes/inválidos mostram ERRO no
     *  terminal+toast — a app NUNCA fecha por um ficheiro mau. */
    private void runImport(java.util.List<android.net.Uri> docs) {
        String copied = null;
        String err = null;
        // limite de segurança: 512 MB por ficheiro (o GLTF parseia em
        // RAM; acima disto o telemóvel morre noutras frentes primeiro)
        final long MAX_BYTES = 512L * 1024L * 1024L;
        try {
            // C2: valida o PRINCIPAL pelo nome; extras copiam-se tal
            // quais (.bin/.png/.jpg do .gltf)
            String mainName = queryDisplayName(docs.get(0));
            if (mainName == null || mainName.isEmpty()) mainName = "modelo.glb";
            String ml = mainName.toLowerCase();
            final boolean mlModel = ml.endsWith(".glb") || ml.endsWith(".gltf");
            final boolean mlImage = ml.endsWith(".png") || ml.endsWith(".jpg") || ml.endsWith(".jpeg");
            final boolean mlAudio = ml.endsWith(".ogg") || ml.endsWith(".wav");
            if (!mlModel && !mlImage && !mlAudio) {
                err = "escolhe primeiro um .glb/.gltf, imagem (.png/.jpg) "
                      + "ou áudio (.ogg/.wav): " + mainName;
            } else {
                final String dstFolder = mlModel ? "Assets/Imported"
                        : mlImage ? "Assets/Textures" : "Assets/Audio";
                // B2: copiar para a raiz do PROJECTO ABERTO (nunca uma
                // raiz fixa): o AssetManager resolve os caminhos
                // relativos a BindProject(rootDir) — copiar para
                // MeuProjeto quando está outro projecto aberto fazia o
                // asset "desaparecer".
                String root = EditorJni.getCurrentProjectRoot();
                if (root == null || root.trim().isEmpty())
                    root = nativeGetFilesRoot(); // sem projecto: default
                java.io.File dir = new java.io.File(root, dstFolder);
                if (!dir.exists() && !dir.mkdirs())
                    err = "sem acesso a " + dir;
                if (err == null) {
                    for (android.net.Uri doc : docs) {
                        String name = queryDisplayName(doc);
                        if (name == null || name.isEmpty())
                            name = "extra_" + doc.getLastPathSegment();
                        // P4: tamanho CONHECIDO antes de copiar (cursor
                        // SIZE) — rejeitar >512MB sem despejar 512MB no
                        // disco primeiro
                        long srcSize = querySize(doc);
                        if (srcSize > MAX_BYTES) {
                            err = "ficheiro demasiado grande (" + srcSize
                                  + " bytes > 512 MB): " + name;
                            EditorJni.javaLog(3, "IMPORT",
                                    "passo 2/5 cópia: REJEITADO — " + name
                                    + " tem " + srcSize + " bytes (limite 512 MB)");
                            break;
                        }
                        java.io.File dst = new java.io.File(dir, name);
                        long t0 = android.os.SystemClock.elapsedRealtime();
                        try (java.io.InputStream is = getContentResolver().openInputStream(doc);
                             java.io.OutputStream os = new java.io.FileOutputStream(dst)) {
                            byte[] buf = new byte[65536];
                            int n;
                            while ((n = is.read(buf)) > 0) os.write(buf, 0, n);
                        }
                        if (dst.length() == 0) {
                            err = "cópia vazia: " + name;
                            dst.delete();
                            EditorJni.javaLog(3, "IMPORT",
                                    "passo 2/5 cópia: VAZIO — " + name);
                            break;
                        }
                        // P3: cópia registada com NOME e TAMANHO (e tempo
                        // da cópia — ficheiros grandes tornam-se visíveis)
                        EditorJni.javaLog(1, "IMPORT",
                                "passo 2/5 cópia: " + name + " — "
                                + dst.length() + " bytes em "
                                + (android.os.SystemClock.elapsedRealtime() - t0)
                                + " ms");
                        if (doc == docs.get(0))
                            copied = dstFolder + "/" + name;
                    }
                }
            }
        } catch (Exception e) {
            android.util.Log.w("VYGO", "import SAF falhou: " + e);
            err = "excepção: " + e;
            copied = null;
        }
        final String copiedF = copied, errF = err;
        runOnUiThread(() -> {
            if (copiedF != null) {
                // ETAPA 2: import pela bridge da UI nativa (thread SDL).
                // O RESULTADO real (ok/erro com o MOTIVO do importador)
                // chega pelo poll do importResult() no EditorUi.refresh().
                final boolean bModel = copiedF.startsWith("Assets/Imported/");
                if (bModel) EditorJni.importGlb(copiedF);
                else EditorJni.importAsset(copiedF);
                android.widget.Toast.makeText(this,
                        "A importar: " + copiedF,
                        android.widget.Toast.LENGTH_SHORT).show();
            } else {
                android.util.Log.e("VYGO", "import SAF rejeitado: " + errF);
                EditorJni.javaLog(3, "IMPORT",
                        "FALHOU antes do núcleo: "
                        + (errF != null ? errF : "desconhecido"));
                android.widget.Toast.makeText(this,
                        "Importação falhou: " + (errF != null ? errF : "desconhecido"),
                        android.widget.Toast.LENGTH_LONG).show();
            }
        });
    }

    /** P4: tamanho do documento (SAF) em bytes, -1 se desconhecido. */
    private long querySize(Uri doc) {
        try (android.database.Cursor c = getContentResolver().query(
                doc, null, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                int ci = c.getColumnIndex(android.provider.OpenableColumns.SIZE);
                if (ci >= 0 && !c.isNull(ci)) return c.getLong(ci);
            }
        } catch (Exception e) { /* best effort */ }
        return -1;
    }

    /** Nome de exibição do documento (SAF) — best effort. */
    private String queryDisplayName(Uri doc) {
        try (android.database.Cursor c = getContentResolver().query(
                doc, null, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                int ci = c.getColumnIndex(android.provider.OpenableColumns.DISPLAY_NAME);
                if (ci >= 0) return c.getString(ci);
            }
        } catch (Exception e) { /* best effort */ }
        return null;
    }

    /** Última pasta escolhida (guarda em prefs) — chamado do nativo. */
    public String getSavedProjectsTree() {
        return getSharedPreferences("vygo", MODE_PRIVATE)
               .getString("projectsTree", "");
    }

    /** M7 FIX H / C2: abre o seletor SAF para importar .gltf/.glb
     *  (multi-select: .gltf + .bin + texturas na mesma selecção). */
    public void pickModelFile() {
        runOnUiThread(() -> {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            i.addCategory(Intent.CATEGORY_OPENABLE);
            i.setType("*/*");
            i.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true); // C2: .gltf+.bin+tex
            i.putExtra(Intent.EXTRA_MIME_TYPES, new String[]{
                    "model/gltf+json", "model/gltf-binary",
                    "application/octet-stream",
                    "image/png", "image/jpeg", "image/ktx",
                    "audio/ogg", "audio/x-wav", "audio/wav"});
            i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            startActivityForResult(i, REQ_IMPORT_MODEL);
        });
    }

    // ---------------------------------------------- SAF (DocumentFile)

    /** Última árvore SAF (String URI); "" se o utilizador ainda não escolheu. */
    private Uri treeUri() {
        String saved = getSavedProjectsTree();
        if (saved == null || saved.isEmpty()) return null;
        try { return Uri.parse(saved); } catch (Exception e) { return null; }
    }

    /**
     * Escreve um ficheiro na árvore SAF (cria diretórios do caminho se
     * faltarem). Chamado do nativo (vygo_android_jni.cpp).
     */
    public boolean safWrite(String relPath, String content) {
        Uri tree = treeUri();
        if (tree == null) return false;
        try {
            DocumentFile dir = DocumentFile.fromTreeUri(this, tree);
            if (dir == null) return false;
            String[] parts = relPath.split("/");
            for (int i = 0; i < parts.length - 1; i++) {
                if (parts[i].isEmpty()) continue;
                DocumentFile sub = dir.findFile(parts[i]);
                dir = (sub != null) ? sub : dir.createDirectory(parts[i]);
                if (dir == null) return false;
            }
            String name = parts[parts.length - 1];
            DocumentFile f = dir.findFile(name);
            if (f == null) f = dir.createFile("text/plain", name);
            if (f == null) return false;
            java.io.OutputStream os = getContentResolver()
                .openOutputStream(f.getUri(), "w");
            if (os == null) return false;
            os.write(content.getBytes(java.nio.charset.StandardCharsets.UTF_8));
            os.close();
            return true;
        } catch (Exception e) {
            android.util.Log.w("VYGO", "safWrite falhou: " + e);
            return false;
        }
    }

    /** Lê um ficheiro da árvore SAF; "" se ausente/erro. */
    public String safRead(String relPath) {
        Uri tree = treeUri();
        if (tree == null) return "";
        try {
            DocumentFile dir = DocumentFile.fromTreeUri(this, tree);
            if (dir == null) return "";
            String[] parts = relPath.split("/");
            for (int i = 0; i < parts.length - 1; i++) {
                if (parts[i].isEmpty()) continue;
                dir = dir.findFile(parts[i]);
                if (dir == null) return "";
            }
            DocumentFile f = dir.findFile(parts[parts.length - 1]);
            if (f == null) return "";
            java.io.InputStream is = getContentResolver().openInputStream(f.getUri());
            if (is == null) return "";
            java.io.ByteArrayOutputStream bos = new java.io.ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            int n;
            while ((n = is.read(buf)) > 0) bos.write(buf, 0, n);
            is.close();
            return bos.toString("UTF-8");
        } catch (Exception e) {
            return "";
        }
    }

    // ------------------------------------------------------------- JNI

    /** Chamado do C++ quando o utilizador escolhe a pasta SAF. */
    protected native void nativeSetProjectsTree(String treeUri);

    /** Chamado do Java quando o modelo foi copiado para a pasta privada. */
    protected native void nativePendingModelImport(String relPath);

    /** M9/A6: raiz que o nativo usa (AndroidFilesDir()+"/MeuProjeto"). */
    protected native String nativeGetFilesRoot();

    /** Bloco 8: pasta PRIVADA da app (AndroidFilesDir() puro, sem
     *  projecto) — base dos crash reports nativos e Java. */
    protected native String nativeGetAppFilesRoot();

    /** ETAPA 2: autosave síncrono (onPause) — implementado na bridge
     *  da UI nativa (vygo_android_editor_jni.cpp). */
    protected native void nativeSaveNow();
}
