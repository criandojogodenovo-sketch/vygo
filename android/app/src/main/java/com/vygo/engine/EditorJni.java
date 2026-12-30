package com.vygo.engine;

/**
 * ETAPA 2 — fachada JNI da camada de comandos (C++ EditorCommands).
 * Os métodos nativos vivem em vygo_android_editor_jni.cpp e são
 * despachados para o thread SDL (o editor processa-os no hook do
 * frame). Comandos = fila; consultas = snapshot por frame.
 * Todas as chamadas são seguras de QUALQUER thread.
 */
public final class EditorJni {
    private EditorJni() {}

    // ---- ferramentas (espelha ved::Tool) ----
    public static final int TOOL_SELECT = 0;
    public static final int TOOL_MOVE = 1;
    public static final int TOOL_ROTATE = 2;
    public static final int TOOL_SCALE = 3;

    // ---- consultas (snapshot; JSON simples) ----
    /** Estado geral: dirty, count, tool, space, canUndo, canRedo, snap. */
    public static native String state();
    /** Hierarquia: {"objects":[{id,name,icon,sel,children:[...]}]}. */
    public static native String hierarchy();
    /** Inspector do selecionado: id,name,pos,rot,scale,comps[] (ou {}). */
    public static native String inspector();
    /** Terminal: linhas separadas por \n. */
    public static native String terminal();
    /** Catálogo "menu +": linhas id|nome|categoria|ícone. */
    public static native String objectCatalog();
    /** B2: raiz do projecto ABERTO (caminho completo; "" se nenhum).
     *  O import SAF copia para <raiz>/Assets/Imported. */
    public static native String getCurrentProjectRoot();
    /** B3: assets do projecto: linhas "path|kind|meta|cached"
     *  (kind: 0 model, 1 texture, 2 audio). */
    public static native String getAssets();
    /** B3: importa imagem/áudio já copiado para o projecto (relativo). */
    public static native void importAsset(String relPath);
    /** B3: pré-audição de áudio pelo NÚCLEO (SDL audio, 3 plataformas). */
    public static native void playAudio(String relPath);
    /** B3: para a pré-audição. */
    public static native void stopAudio();
    /** B5: ferramenta de navegação do arrasto de 1 dedo (0 orbitar/1 pan/2 zoom). */
    public static native void setCameraNav(int nav);
    /** P3: rect LIVRE da viewport em px lógicos (sem painéis) — o núcleo
     *  usa-o para alinhar toque/raio/aspecto com a área visível. */
    public static native void setViewportRect(float x, float y,
                                              float w, float h);
    /** B10: encaminha um log Java para o terminal do editor (núcleo). */
    public static native void javaLog(int severity, String tag, String message);

    // ---- comandos (fila -> thread SDL) ----
    public static native void setTool(int tool);
    /** 0 = Global, 1 = Local. */
    public static native void setSpace(int space);
    public static native void toggleSnap(boolean on);
    public static native void setSnapValues(float pos, float rot, float scale);
    public static native void undo();
    public static native void redo();
    public static native void save();
    /** Índice no catálogo (objectCatalog por ordem). */
    public static native void createObject(int catalogIndex);
    public static native void select(long packedId);
    public static native void rename(long packedId, String newName);
    public static native void duplicate();
    public static native void deleteSelected();
    public static native void createChild(long parentPackedId);
    public static native void setTransform(long packedId,
        float px, float py, float pz,
        float rx, float ry, float rz,
        float sx, float sy, float sz);
    /** Luz: cor rgb [0..1], intensidade, alcance, ângulos em graus. */
    public static native void setLight(long packedId,
        float r, float g, float b, float intensity, float range,
        float outerDeg, float innerDeg);
    public static native void toggleLightEnabled(long packedId);

    // ---- B2: inspector (activo + componentes) ----
    /** Activa/desactiva o objecto (activo = visível na cena). */
    public static native void toggleActive(long packedId);

    // FASE 4 (bloco 2): corpo físico (inspector Android)
    public static native void setBody(long packedId, float mass,
                                      float friction, float restitution,
                                      boolean gravityOn);
    public static native void setBodyType(long packedId, int type);

    // FASE 4 (bloco 3): colisor (inspector Android)
    public static native void setColliderShape(long packedId, int shape);
    public static native void setColliderSize(long packedId, float sx,
                                              float sy, float sz);
    public static native void setColliderOffset(long packedId, float ox,
                                                float oy, float oz);
    public static native void setColliderRotation(long packedId, float rx,
                                                  float ry, float rz);
    public static native void setColliderTrigger(long packedId, boolean on);
    public static native void setColliderMesh(long packedId, String mesh);
    public static native void setCollidersVisible(boolean on);

    // FASE 4 (bloco 4): modo play (ecrã inteiro, mesma Activity)
    public static native void play();
    public static native void pausePlay();
    public static native void stopPlay();
    /** Adiciona componente: "mesh" | "camera" | "light_dir" |
     *  "light_point" | "light_spot". Devolve true se adicionou. */
    public static native boolean addComponent(long packedId, String type);
    public static native void focus();
    public static native void resetView();

    // ---- gestos da viewport (a UI já filtrou painéis) ----
    /** down=true: início do toque; down=false: fim (select/viewport). */
    public static native void viewportTouch(float x, float y, boolean down);
    /** Arrasto do dedo (px da janela). */
    public static native void viewportDrag(float x, float y);
    public static native void viewportUp();

    /** Import GLB: caminho relativo copiado pela Activity (SAF). */
    public static native void importGlb(String relPath);

    /** P4: resultado do último import: "ok" | "erro: motivo". */
    public static native String importResult();

    /** P2: troca de projecto (raiz na pasta da app). isNew=1 cria. */
    public static native void switchProject(String rootDir, int isNew);

    /** P2: resultado da última troca: "ok" | "erro: motivo". */
    public static native String projectSwitchResult();

    /** Limpa o terminal (ring de diagnóstico). */
    public static native void clearTerminal();

    // ---- B4: definições (grelha + sensibilidade da câmara) ----
    /** Grelha do chão visível? (definições) */
    public static native boolean getGridVisible();
    /** Mostra/esconde a grelha do chão. */
    public static native void setGridVisible(boolean on);
    /** Sensibilidade da câmara (0.1..4; 1 = base). */
    public static native float getCameraSensitivity();
    /** Define a sensibilidade da câmara (orbitar/pan/zoom). */
    public static native void setCameraSensitivity(float multiplier);
}
