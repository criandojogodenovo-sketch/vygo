package com.vygo.engine;

import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.net.Uri;
import android.os.Bundle;
import android.view.WindowManager;
import android.provider.DocumentsContract;
import androidx.documentfile.provider.DocumentFile;
import org.libsdl.app.SDLActivity;

/**
 * VYGO Editor — activity principal (Marco 5B).
 * Estende SDLActivity: o nativo (libvygo-editor.so) entra por SDL_main.
 * A camada Java trata de: SAF (escolha de pasta de projetos e
 * persistência de URI), teclado para campos numéricos e ciclo de vida.
 */
public class MainActivity extends SDLActivity {
    private static final int REQ_OPEN_PROJECT_DIR = 7001;
    private static final int REQ_IMPORT_MODEL = 7002; // M7 FIX H

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        // ecrã ligado durante edição; sem bloqueio acidental
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

        // M9/A1: LANDSCAPE permanente (sensorLandscape do manifest já o
        // garante; reforço aqui para clareza e para o caso de o manifest
        // ser fundido por uma flavor/ABI diferente).
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    @Override
    protected void onResume() {
        super.onResume();
        // M9/A1: ANTES libertava para FULL_SENSOR — a app voltava a
        // portrait ao regressar do seletor SAF/background/Activity.
        // Landscape é a orientação do editor; NUNCA libertar para sensor
        // livre. (sensorLandscape já cobre rotação 180°.)
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    @Override
    protected String[] getLibraries() {
        return new String[]{
                "vygo-editor"      // engine + editor + SDL3 (merge CMake)
        };
    }

    // ------------------------------------------------------------- SAF

    /** Pede ao utilizador a pasta raiz de projetos (SAF). */
    public void pickProjectsFolder() {
        // Chamada nativa pode ocorrer no thread SDL; startActivityForResult
        // tem de correr no thread de UI (5B.5 auditoria JNI).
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
        if (requestCode == REQ_OPEN_PROJECT_DIR && resultCode == RESULT_OK && data != null) {
            Uri tree = data.getData();
            if (tree == null) return;
            // persistir permissões (sobrevive a reinícios)
            int flags = Intent.FLAG_GRANT_READ_URI_PERMISSION
                      | Intent.FLAG_GRANT_WRITE_URI_PERMISSION;
            try {
                getContentResolver().takePersistableUriPermission(tree, flags);
            } catch (SecurityException se) {
                // algumas pastas não são persistíveis; seguem válidas nesta sessão
            }
            nativeSetProjectsTree(tree.toString());
        }
        // M7 FIX H / M9 A6: modelo escolhido no SAF — copiar para a raiz
        // que o NATIVO usa (nativeGetFilesRoot = AndroidFilesDir() +
        // "/MeuProjeto"; ANTES era getFilesDir() fixo — raiz divergente:
        // o import procurava no diretório errado e falhava).
        if (requestCode == REQ_IMPORT_MODEL && resultCode == RESULT_OK && data != null) {
            Uri doc = data.getData();
            if (doc == null) return;
            String copied = null;
            String err = null;
            try {
                String name = queryDisplayName(doc);
                if (name == null || name.isEmpty()) name = "modelo.glb";
                String nl = name.toLowerCase();
                if (!nl.endsWith(".glb") && !nl.endsWith(".gltf")) {
                    err = "tipo nao suportado: " + name;
                } else {
                    String root = nativeGetFilesRoot(); // M9/A6: raiz nativa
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
                        if (dst.length() == 0) { err = "copia vazia: " + name; dst.delete(); }
                        else copied = "Assets/Imported/" + name;
                    }
                }
            } catch (Exception e) {
                android.util.Log.w("VYGO", "import SAF falhou: " + e);
                err = "excecao: " + e;
                copied = null;
            }
            if (copied != null) {
                nativePendingModelImport(copied);
            } else {
                android.util.Log.e("VYGO", "import SAF rejeitado: " + err);
                android.widget.Toast.makeText(this,
                        "Importacao falhou: " + (err != null ? err : "desconhecido"),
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

    // ---------------------------------------------------- teclado/inputs

    /** Mostra o teclado para campos numéricos do ImGui (chamado nativo).
     *  A SDLActivity fornece SDLStartTextInput(); o posicionamento é
     *  gerido pelo SO (campo na parte inferior). */
    public void showTextInput(int x, int y, int w, int h) {
        runOnUiThread(() -> {
            // API pública da SDLActivity (JNI nativo incluído na SDL)
            org.libsdl.app.SDLActivity.showTextInput(0, x, y, w, h);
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
            // criar subdiretórios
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

    /** M9/A6: raiz que o nativo usa (AndroidFilesDir()+"/MeuProjeto") —
     *  o Java copia os imports para a MESMA raiz do AssetManager. */
    protected native String nativeGetFilesRoot();
}
