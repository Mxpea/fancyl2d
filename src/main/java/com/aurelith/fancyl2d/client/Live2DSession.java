package com.aurelith.fancyl2d.client;

import com.aurelith.fancyl2d.FancyL2D;
import java.io.IOException;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.GuiGraphicsExtractor;
import net.minecraft.client.gui.screens.Screen;

/** Owns one native Live2D instance independently of the lifetime of a FancyMenu element object. */
final class Live2DSession implements AutoCloseable {
    private static final long LOAD_TIMEOUT = 120_000_000_000L;
    private Live2DSettings settings;
    private final NativeLive2DInstance instance;
    private final long started = System.nanoTime();
    private long entranceStart;
    private boolean entranceStarted;
    private double lastX = Double.NaN;
    private double lastY = Double.NaN;
    private Live2DElement owner;
    private DrawnArea drawnArea;
    private final Live2DDialogue.State dialogueState = new Live2DDialogue.State();

    private record DrawnArea(Screen screen, int x, int y, int width, int height) {
        boolean contains(Screen clickedScreen, double mouseX, double mouseY) {
            return screen == clickedScreen && mouseX >= x && mouseX < x + (double) width
                && mouseY >= y && mouseY < y + (double) height;
        }
    }

    private boolean running = true;
    private boolean closed;

    Live2DSession(Live2DSettings settings) throws IOException {
        this.settings = settings;
        var source = ModelSource.resolve(Live2DPaths.modelsDir(), settings.model());
        this.instance = new NativeLive2DInstance(source, settings);
        FancyL2D.LOGGER.debug("Opened native Live2D session for {} ({})", settings.model(),
            settings.fps() <= 0 ? "unlimited FPS" : settings.fps() + " FPS target");
    }

    Live2DSettings settings() { return settings; }

    boolean matchesModel(Live2DSettings other) {
        return settings.model().equals(other.model());
    }

    void updateSettings(Live2DSettings updated) {
        if (this.settings.equals(updated)) return;
        this.settings = updated;
        lastX = lastY = Double.NaN;
        if (updated.follow() <= 0) {
            instance.setDragging(0.0f, 0.0f);
        }
        instance.updateSettings(updated);
    }

    boolean isOwnedBy(Live2DElement element) { return owner == element; }

    void attach(Live2DElement element) {
        owner = element;
        drawnArea = null;
        lastX = lastY = Double.NaN;
    }

    void detach(Live2DElement element) {
        if (owner == element) {
            owner = null;
            drawnArea = null;
            dialogueState.clearActiveBubble();
        }
    }

    boolean ready() { return instance.ready(); }

    boolean failed() {
        return instance.failed() || (!instance.ready() && System.nanoTime() - started > LOAD_TIMEOUT);
    }

    void updateAnimation(boolean keepHidden) {
        if (!instance.ready()) return;
        boolean shouldRun = owner != null && !keepHidden;
        if (shouldRun != running) {
            instance.setAnimating(shouldRun);
            running = shouldRun;
        }
    }

    void render(GuiGraphicsExtractor graphics, int x, int y, int width, int height, float opacity,
                int surfaceWidth, int surfaceHeight, int mouseX, int mouseY, Live2DEntrance entrance, int slideDurationMs) {
        if (!ready()) return;
        updateAnimation(false);
        long now = System.nanoTime();
        var frame = entrance.frame(entranceStarted ? now - entranceStart : 0, width, height, slideDurationMs);
        x += frame.x();
        y += frame.y();
        opacity *= frame.alpha();
        if (settings.follow() > 0) {
            double targetX = Math.clamp(2.0 * (mouseX - x) / width - 1.0, -1.0, 1.0);
            double targetY = Math.clamp(1.0 - 2.0 * (mouseY - y) / height, -1.0, 1.0);
            if (targetX != lastX || targetY != lastY) {
                instance.setDragging((float) targetX, (float) targetY);
                lastX = targetX;
                lastY = targetY;
            }
        }
        boolean drawn = instance.renderAndDraw(graphics, x, y, width, height, surfaceWidth, surfaceHeight, opacity);
        if (drawn && !entranceStarted) {
            entranceStart = now;
            entranceStarted = true;
            entrance.startPose(instance, slideDurationMs);
        }
        drawnArea = drawn && opacity > 0 ? new DrawnArea(Minecraft.getInstance().screen, x, y, width, height) : null;
        if (drawn && opacity > 0 && owner != null) {
            if (owner.dialogues.isEmpty()) {
                dialogueState.clearActiveBubble();
            } else {
                Live2DDialogueRenderer.renderBubble(graphics, dialogueState, x, y, width, height, opacity, now);
            }
        }
    }

    void replayEntrance() { entranceStarted = false; }

    void reactToClick(Screen screen, double mouseX, double mouseY) {
        if (owner == null) return;
        performClickAction(owner.leftClickAction, screen, mouseX, mouseY);
    }

    void reactToRightClick(Screen screen, double mouseX, double mouseY) {
        if (owner == null || owner.inEditor()) return;
        performClickAction(owner.rightClickAction, screen, mouseX, mouseY);
    }

    private void performClickAction(Live2DClickAction action, Screen screen, double mouseX, double mouseY) {
        if (action == null || action.kind() == Live2DClickAction.Kind.NONE) return;
        if (owner == null || drawnArea == null || !ready() || !drawnArea.contains(screen, mouseX, mouseY)
            || !owner.shouldRender() || !owner.isScreenPointVisibleInContainer(mouseX, mouseY)) return;
        try {
            switch (action.kind()) {
                case DEFAULT -> {
                    float normX = (float) Math.clamp(2.0 * (mouseX - drawnArea.x()) / drawnArea.width() - 1.0, -1.0, 1.0);
                    float normY = (float) Math.clamp(1.0 - 2.0 * (mouseY - drawnArea.y()) / drawnArea.height(), -1.0, 1.0);
                    instance.onTap(normX, normY);
                }
                case SQUASH_BLINK -> instance.triggerReaction();
                case DIALOGUE -> {
                    if (!owner.dialogues.isEmpty()) {
                        dialogueState.trigger(owner.dialogues, owner.dialogueMode, owner.dialogueDurationSec);
                    }
                }
                case MOTION -> instance.playMotion(action.target(), action.index());
                case EXPRESSION -> instance.setExpression(action.target());
                case NONE -> {}
            }
        } catch (RuntimeException | LinkageError failure) {
            FancyL2D.LOGGER.warn("Could not perform click action {} on Live2D model {}",
                action.serialize(), settings.model(), failure);
        }
    }

    @Override
    public void close() {
        if (closed) return;
        closed = true;
        owner = null;
        try {
            instance.close();
        } catch (RuntimeException | LinkageError failure) {
            FancyL2D.LOGGER.warn("Could not close native Live2D session", failure);
        } finally {
            FancyL2D.LOGGER.debug("Closed native Live2D session for {}", settings.model());
        }
    }
}
