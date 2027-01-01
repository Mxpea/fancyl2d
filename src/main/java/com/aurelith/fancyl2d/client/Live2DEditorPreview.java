package com.aurelith.fancyl2d.client;

import com.aurelith.fancyl2d.FancyL2D;
import de.keksuccino.fancymenu.customization.layout.editor.LayoutEditorScreen;
import java.io.IOException;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.GuiGraphicsExtractor;

/** A single opt-in preview, scoped to the currently open layout editor. */
final class Live2DEditorPreview {
    private static final int MAX_PREVIEW_SURFACE = 1024;
    private static final long RENDER_GRACE = 250_000_000L;
    private static LayoutEditorScreen editor;
    private static String selectedElement;
    private static Live2DSession session;
    private static String failedModel;
    private static long lastRender;

    static boolean selected(LayoutEditorScreen layoutEditor, Live2DElement element) {
        return editor == layoutEditor && element.getInstanceIdentifier().equals(selectedElement);
    }

    static void toggle(LayoutEditorScreen layoutEditor, Live2DElement element) {
        boolean wasSelected = selected(layoutEditor, element);
        clear();
        if (!wasSelected) {
            editor = layoutEditor;
            selectedElement = element.getInstanceIdentifier();
        }
    }

    static void render(Live2DElement element, GuiGraphicsExtractor graphics, int mouseX, int mouseY) {
        var current = LayoutEditorScreen.getCurrentInstance();
        if (current == null || !selected(current, element) || Minecraft.getInstance().screen != current) {
            element.drawEditorPlaceholder(graphics);
            return;
        }
        String message = renderSelected(element, graphics, mouseX, mouseY);
        element.drawError(graphics, message);
    }

    private static String renderSelected(Live2DElement element, GuiGraphicsExtractor graphics, int mouseX, int mouseY) {
        int width = element.getAbsoluteWidth();
        int height = element.getAbsoluteHeight();
        if (width <= 0 || height <= 0) return null;
        var settings = element.settings();
        if (failedModel != null && !failedModel.equals(settings.model())) {
            failedModel = null;
        }
        if (session != null) {
            if (session.matchesModel(settings)) {
                session.updateSettings(settings);
            } else {
                closeSession();
            }
        }
        if (settings.model().isBlank()) return null;
        if (settings.model().equals(failedModel)) return "fancyl2d.load_error";
        var runtimeStatus = NativeRuntime.status();
        if (runtimeStatus != Live2DLoadStatus.READY) {
            closeSession();
            return runtimeStatus.errorMessage;
        }

        double scale = Live2DElement.surfaceScale(width, height, MAX_PREVIEW_SURFACE);
        int surfaceWidth = Math.max(1, (int) Math.round(width * scale));
        int surfaceHeight = Math.max(1, (int) Math.round(height * scale));
        try {
            if (session == null) {
                session = new Live2DSession(settings);
            }
            if (session.failed()) {
                FancyL2D.LOGGER.warn("Live2D editor preview failed or timed out for {}", settings.model());
                closeSession();
                failedModel = settings.model();
                return "fancyl2d.load_error";
            }
            lastRender = System.nanoTime();
            if (!session.isOwnedBy(element)) session.attach(element);
            if (!session.ready()) return null;
            session.render(graphics, element.getAbsoluteX(), element.getAbsoluteY(), width, height, 1,
                surfaceWidth, surfaceHeight, mouseX, mouseY, element.entrance, element.slideDurationMs);
            return null;
        } catch (IOException | RuntimeException | LinkageError failure) {
            closeSession();
            failedModel = settings.model();
            FancyL2D.LOGGER.warn("Could not render Live2D editor preview for {}", settings.model(), failure);
            return "fancyl2d.load_error";
        }
    }

    static void reactToClick(LayoutEditorScreen clickedEditor, double mouseX, double mouseY) {
        if (editor == clickedEditor && session != null && System.nanoTime() - lastRender <= RENDER_GRACE) {
            session.reactToClick(clickedEditor, mouseX, mouseY);
        }
    }

    static void replayEntrance(LayoutEditorScreen layoutEditor, Live2DElement element) {
        if (session != null && selected(layoutEditor, element)) session.replayEntrance();
    }

    static void tick() {
        if (editor == null) return;
        if (LayoutEditorScreen.getCurrentInstance() != editor) {
            clear();
            return;
        }
        boolean editorVisible = Minecraft.getInstance().screen == editor;
        if (editorVisible && !(editor.getElementByInstanceIdentifier(selectedElement) instanceof Live2DEditorElement)) {
            clear();
            return;
        }
        if (session != null && (!editorVisible || System.nanoTime() - lastRender > RENDER_GRACE)) {
            try {
                session.updateAnimation(true);
            } catch (RuntimeException | LinkageError failure) {
                failedModel = session.settings().model();
                closeSession();
                FancyL2D.LOGGER.warn("Could not pause Live2D editor preview", failure);
            }
        }
    }

    static void clear() {
        closeSession();
        editor = null;
        selectedElement = null;
        failedModel = null;
    }

    private static void closeSession() {
        if (session == null) return;
        var old = session;
        session = null;
        old.close();
    }

    private Live2DEditorPreview() {}
}
