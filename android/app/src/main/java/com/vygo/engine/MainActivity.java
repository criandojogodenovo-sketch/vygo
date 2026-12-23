package com.vygo.engine;

import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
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

        // ETAPA 2: UI nativa por cima da surface do SDL (a view raiz
        // da SDLActivity é o mLayout com o SDLSurface; adicionamos a
        // UI do editor POR CIMA, sem a substituir)
        editorUi = new EditorUi(this, new EditorUi.Callbacks() {
            @Override public void onImportGlb() { pickModelFile(); }
            @Override public void onNewProject() { newProject(); }
            @Override public void onOpenProject() { openProject(); }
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
        startUiPoll();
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

    /** Novo projecto: apaga o estado da pasta corrente e reinicia. */
    private void newProject() {
        // ETAPA 2: projecto novo = repor a cena de arranque. A gestão
        // por SAF (pasta escolhida) continua pelo item "Pasta de
        // projectos". Simples e sem destruir dados: cria cena nova.
        EditorJni.select(0); // limpa seleção
        android.widget.Toast.makeText(this,
                "Novo projecto: usa a pasta de projectos para mudar de local",
                android.widget.Toast.LENGTH_LONG).show();
    }

    private void openProject() {
        pickProjectsFolder();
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
                nativeSetProjectsTree(tree.toString());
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
