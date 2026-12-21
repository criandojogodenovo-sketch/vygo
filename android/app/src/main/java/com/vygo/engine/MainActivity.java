package com.vygo.engine;

import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.view.WindowManager;
import android.provider.DocumentsContract;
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
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                 | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
        startActivityForResult(i, REQ_OPEN_PROJECT_DIR);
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

    /** Mostra o teclado para campos numéricos do ImGui (chamado nativo). */
    public void showTextInput(int x, int y, int w, int h) {
        runOnUiThread(() -> {
            // SDLInputConnection já existe; exibir por API pública
            superShowTextInput(x, y, w, h);
        });
    }

    private void superShowTextInput(int x, int y, int w, int h) {
        // delega na SDLActivity (método nativo existente)
        org.libsdl.app.SDLActivity.onNativeShowTextInput(0, x, y, w, h);
    }

    // ------------------------------------------------------------- JNI

    /** Chamado do C++ quando o utilizador escolhe a pasta SAF. */
    protected native void nativeSetProjectsTree(String treeUri);
}
