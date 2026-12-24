package com.vygo.engine;

import android.content.Intent;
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

    private EditorUi editorUi;
    private Handler uiPoll;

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

        // ETAPA 2: UI nativa por cima da surface do SDL (a view raiz
        // da SDLActivity é o mLayout com o SDLSurface; adicionamos a
        // UI do editor POR CIMA, sem a substituir)
        editorUi = new EditorUi(this, new EditorUi.Callbacks() {
            @Override public void onImportGlb() { pickModelFile(); }
            @Override public void onNewProject() { newProject(); }
            @Override public void onOpenProject() { openProject(); }
            @Override public void onSaveToSaf() { saveProjectToSaf(); }
            @Override public void onProjectsFolder() { pickProjectsFolder(); }
        });
        ViewGroup sdlContent = (ViewGroup) getContentView();
        android.widget.FrameLayout.LayoutParams lp =
                new android.widget.FrameLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.MATCH_PARENT);
        sdlContent.addView(editorUi.build(), lp);

        // poll do snapshot nativo (~10 Hz; leve — strings pequenas)
        uiPoll = new Handler(Looper.getMainLooper());
    }

    @Override
    protected void onResume() {
        super.onResume();
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
        applyImmersiveFullscreen(); // FIX 2: reaplicar (reset ao voltar)
        startUiPoll();
    }

    /**
     * FIX 2: modo imersivo (Android 11+ WindowInsetsController; fallback
     * systemUiVisibility para API < 30). Com layoutInDisplayCutoutMode=
     * shortEdges (tema/manifest) o conteúdo estende ao recorte SEM a
     * faixa preta de ~64px à direita que o telemóvel mostrava.
     */
    private void applyImmersiveFullscreen() {
        getWindow().getDecorView().setOnApplyWindowInsetsListener((v, insets) -> {
            // deixa os insets chegar às views (gestos do sistema)
            return insets;
        });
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

    /** Novo projecto: cria na pasta SAF (ou da app se ainda não escolhida). */
    private void newProject() {
        String name = "Projeto" + System.currentTimeMillis() % 1000;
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
        // M7 FIX H / M9 A6: modelo escolhido no SAF — copiar para a raiz
        // que o NATIVO usa e notificar a UI nativa (import no thread SDL).
        if (requestCode == REQ_IMPORT_MODEL) {
            if (resultCode != RESULT_OK || data == null || data.getData() == null) {
                android.widget.Toast.makeText(this,
                        "Importação cancelada", android.widget.Toast.LENGTH_SHORT).show();
                return; // cancelar NÃO fecha a app
            }
            Uri doc = data.getData();
            String copied = null;
            String err = null;
            try {
                String name = queryDisplayName(doc);
                if (name == null || name.isEmpty()) name = "modelo.glb";
                String nl = name.toLowerCase();
                if (!nl.endsWith(".glb") && !nl.endsWith(".gltf")) {
                    err = "tipo não suportado: " + name;
                } else {
                    String root = nativeGetFilesRoot(); // raiz nativa
                    java.io.File dir = new java.io.File(root, "Assets/Imported");
                    if (!dir.exists() && !dir.mkdirs())
                        err = "sem acesso a " + dir;
                    if (err == null) {
                        java.io.File dst = new java.io.File(dir, name);
                        try (java.io.InputStream is = getContentResolver().openInputStream(doc);
                             java.io.OutputStream os = new java.io.FileOutputStream(dst)) {
                            byte[] buf = new byte[8192];
                            int n;
                            while ((n = is.read(buf)) > 0) os.write(buf, 0, n);
                        }
                        if (dst.length() == 0) { err = "cópia vazia: " + name; dst.delete(); }
                        else copied = "Assets/Imported/" + name;
                    }
                }
            } catch (Exception e) {
                android.util.Log.w("VYGO", "import SAF falhou: " + e);
                err = "excepção: " + e;
                copied = null;
            }
            if (copied != null) {
                // ETAPA 2: import pela bridge da UI nativa (thread SDL)
                EditorJni.importGlb(copied);
                android.widget.Toast.makeText(this,
                        "Importado: " + copied, android.widget.Toast.LENGTH_SHORT).show();
            } else {
                android.util.Log.e("VYGO", "import SAF rejeitado: " + err);
                android.widget.Toast.makeText(this,
                        "Importação falhou: " + (err != null ? err : "desconhecido"),
                        android.widget.Toast.LENGTH_LONG).show();
            }
        }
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

    /** M7 FIX H: abre o seletor de ficheiros SAF para importar .gltf/.glb. */
    public void pickModelFile() {
        runOnUiThread(() -> {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            i.addCategory(Intent.CATEGORY_OPENABLE);
            i.setType("*/*");
            i.putExtra(Intent.EXTRA_MIME_TYPES, new String[]{
                    "model/gltf+json", "model/gltf-binary",
                    "application/octet-stream"});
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

    /** ETAPA 2: autosave síncrono (onPause) — implementado na bridge
     *  da UI nativa (vygo_android_editor_jni.cpp). */
    protected native void nativeSaveNow();
}
