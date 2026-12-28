package com.aurelith.fancyl2d.client;

import com.aurelith.fancyl2d.FancyL2D;
import com.mojang.blaze3d.opengl.GlStateManager;
import com.mojang.blaze3d.systems.RenderSystem;
import java.io.IOException;
import java.lang.foreign.MemorySegment;
import java.nio.file.Path;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.GuiGraphicsExtractor;
import net.minecraft.client.renderer.RenderPipelines;

final class NativeLive2DInstance implements AutoCloseable {
    private static final int GL_TEXTURE0 = 33984;

    private enum LoadState { LOADING, READY, FAILED }

    private final Live2DSettings settings;
    private final Object lifecycleLock = new Object();

    private volatile LoadState loadState = LoadState.LOADING;
    private MemorySegment handle = MemorySegment.NULL;
    private boolean closed;

    private NativeGpuTexture gpuTexture;
    private int fboWidth;
    private int fboHeight;
    private boolean renderedOnce;
    private boolean animating = true;
    private long lastRenderNanos;

    NativeLive2DInstance(ModelSource source, Live2DSettings settings) {
        this.settings = settings;
        Fl2dNative api = NativeRuntime.api();
        Thread.ofVirtual().name("FancyL2D Model loader").start(() -> loadAsync(api, source));
    }

    private void loadAsync(Fl2dNative api, ModelSource source) {
        try {
            Path modelDir = source.resolveDirectoryForNative();
            MemorySegment created = api.createModel(modelDir, source.fileName());
            if (created.equals(MemorySegment.NULL)) {
                FancyL2D.LOGGER.warn("Could not load Live2D model {} ({}): {}",
                    settings.model(), source.fileName(), api.lastError());
                loadState = LoadState.FAILED;
                return;
            }
            api.setConfig(created, settings);
            boolean shouldDestroy = false;
            synchronized (lifecycleLock) {
                if (closed) {
                    shouldDestroy = true;
                } else {
                    handle = created;
                    loadState = LoadState.READY;
                }
            }
            if (shouldDestroy) {
                Minecraft.getInstance().execute(() -> destroyHandleSafely(created));
            }
        } catch (IOException | RuntimeException | LinkageError failure) {
            FancyL2D.LOGGER.warn("Could not prepare Live2D model {}", settings.model(), failure);
            loadState = LoadState.FAILED;
        }
    }

    boolean ready() {
        return loadState == LoadState.READY && !closed;
    }

    boolean failed() {
        return loadState == LoadState.FAILED;
    }

    void setAnimating(boolean running) {
        if (running && !this.animating) {
            this.lastRenderNanos = System.nanoTime();
        }
        this.animating = running;
    }

    void startEntrance(int fromX, int fromY, int durationMs) {
        MemorySegment h = currentHandle();
        if (h.equals(MemorySegment.NULL) || !NativeRuntime.isReady()) return;
        NativeRuntime.api().startEntrance(h, fromX, fromY, durationMs);
    }

    void setDragging(float x, float y) {
        MemorySegment h = currentHandle();
        if (h.equals(MemorySegment.NULL) || !NativeRuntime.isReady()) return;
        NativeRuntime.api().setDragging(h, x, y);
    }

    boolean onTap(float x, float y) {
        MemorySegment h = currentHandle();
        if (h.equals(MemorySegment.NULL) || !NativeRuntime.isReady()) return false;
        return NativeRuntime.api().onTap(h, x, y);
    }

    boolean renderAndDraw(GuiGraphicsExtractor graphics, int x, int y, int width, int height,
                          int surfaceWidth, int surfaceHeight, float opacity) {
        RenderSystem.assertOnRenderThread();
        MemorySegment h = currentHandle();
        if (!ready() || h.equals(MemorySegment.NULL) || !NativeRuntime.isReady()) {
            return false;
        }
        if (surfaceWidth <= 0 || surfaceHeight <= 0 || width <= 0 || height <= 0) {
            return false;
        }

        Fl2dNative api = NativeRuntime.api();
        if (gpuTexture == null) {
            gpuTexture = new NativeGpuTexture();
        }

        if (surfaceWidth != fboWidth || surfaceHeight != fboHeight || !gpuTexture.isReady()) {
            int texId = api.resizeFbo(h, surfaceWidth, surfaceHeight);
            if (texId == 0) {
                FancyL2D.LOGGER.warn("fl2d_resize_fbo failed for {}: {}", settings.model(), api.lastError());
                loadState = LoadState.FAILED;
                return false;
            }
            // Invalidate Blaze3D's texture binding cache in case the driver recycled the GL texture ID.
            GlStateManager._activeTexture(GL_TEXTURE0);
            GlStateManager._bindTexture(0);
            gpuTexture.wrap(texId, surfaceWidth, surfaceHeight);
            fboWidth = surfaceWidth;
            fboHeight = surfaceHeight;
            renderedOnce = false;
        }

        long now = System.nanoTime();
        boolean frameDue = !renderedOnce
            || (animating && (settings.fps() <= 0
                || now - lastRenderNanos >= 1_000_000_000L / Math.max(15, settings.fps())));
        if (frameDue) {
            float dt = renderedOnce
                ? (float) Math.clamp((now - lastRenderNanos) / 1_000_000_000.0, 0.0, 0.1)
                : 0.0f;
            lastRenderNanos = now;
            api.update(h, dt);
            api.render(h);
            renderedOnce = true;
        }

        int alpha = Math.round(Math.clamp(opacity, 0.0f, 1.0f) * 255.0f);
        if (alpha <= 0) {
            return true;
        }
        int color = (alpha << 24) | (alpha << 16) | (alpha << 8) | alpha;
        // Flip V from OpenGL bottom-up coordinates to GUI top-down coordinates.
        graphics.blit(
            RenderPipelines.GUI_TEXTURED_PREMULTIPLIED_ALPHA,
            gpuTexture.identifier(),
            x, y,
            0.0f, (float) fboHeight,
            width, height,
            fboWidth, -fboHeight,
            fboWidth, fboHeight,
            color
        );
        return true;
    }

    private MemorySegment currentHandle() {
        synchronized (lifecycleLock) {
            return closed ? MemorySegment.NULL : handle;
        }
    }

    private static void destroyHandleSafely(MemorySegment h) {
        if (h.equals(MemorySegment.NULL) || !NativeRuntime.isReady()) return;
        if (RenderSystem.isOnRenderThread()) {
            NativeRuntime.api().destroyModel(h);
            GlStateManager._activeTexture(GL_TEXTURE0);
            GlStateManager._bindTexture(0);
        } else {
            Minecraft.getInstance().execute(() -> destroyHandleSafely(h));
        }
    }

    @Override
    public void close() {
        MemorySegment toDestroy;
        synchronized (lifecycleLock) {
            if (closed) return;
            closed = true;
            toDestroy = handle;
            handle = MemorySegment.NULL;
        }
        if (gpuTexture != null) {
            NativeGpuTexture tex = gpuTexture;
            gpuTexture = null;
            if (RenderSystem.isOnRenderThread()) {
                tex.dispose();
            } else {
                Minecraft.getInstance().execute(tex::dispose);
            }
        }
        destroyHandleSafely(toDestroy);
    }
}
