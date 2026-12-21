package com.vygo.engine;

import android.content.Intent;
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

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        // ecrã ligado durante edição; sem bloqueio acidental
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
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
    }

    /** Última pasta escolhida (guarda em prefs) — chamado do nativo. */
    public String getSavedProjectsTree() {
        return getSharedPreferences("vygo", MODE_PRIVATE)
               .getString("projectsTree", "");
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
}
