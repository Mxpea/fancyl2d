package com.aurelith.fancyl2d.client;

import com.aurelith.fancyl2d.FancyL2D;
import com.mojang.blaze3d.opengl.GlStateManager;
import com.mojang.blaze3d.systems.RenderSystem;
import java.io.IOException;
import java.lang.foreign.MemorySegment;
import java.nio.file.Path;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.function.Consumer;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.GuiGraphicsExtractor;
import net.minecraft.client.renderer.RenderPipelines;

final class NativeLive2DInstance implements AutoCloseable {
    private static final int GL_TEXTURE0 = 33984;
    private static final long RENDER_ERROR_LOG_INTERVAL_NANOS = 5_000_000_000L;
    private static final ConcurrentHashMap<String, CopyOnWriteArrayList<Consumer<Live2DModelMetrics.AspectRatios>>>
        IN_FLIGHT_PROBES = new ConcurrentHashMap<>();

    private enum LoadState { LOADING, READY, FAILED }

    private volatile Live2DSettings settings;
    private final Object lifecycleLock = new Object();

    private volatile LoadState loadState = LoadState.LOADING;
    private volatile boolean forceRedraw;
    private MemorySegment handle = MemorySegment.NULL;
    private boolean closed;

    private NativeGpuTexture gpuTexture;
    private int fboWidth;
    private int fboHeight;
    private boolean renderedOnce;
    private boolean animating = true;
    private long lastRenderNanos;
    private long lastRenderErrorLogNanos;

    NativeLive2DInstance(ModelSource source, Live2DSettings settings) {
        this.settings = settings;
        Thread.ofVirtual().name("FancyL2D Model loader").start(() -> loadAsync(source));
    }

    private void loadAsync(ModelSource source) {
        try (NativeRuntime.NativeLease lease = NativeRuntime.acquireLease()) {
            if (lease == null) {
                loadState = LoadState.FAILED;
                return;
            }
            Path modelDir = source.resolveDirectoryForNative();
            MemorySegment created = lease.api().createModel(modelDir, source.fileName());
            if (created.equals(MemorySegment.NULL)) {
                FancyL2D.LOGGER.warn("Could not load Live2D model {} ({}): {}",
                    settings.model(), source.fileName(), lease.api().lastError());
                loadState = LoadState.FAILED;
                return;
            }
            float canvasAspect = lease.api().getAspectRatio(created, false);
            float croppedAspect = lease.api().getAspectRatio(created, true);
            Live2DModelMetrics.record(settings.model(), canvasAspect, croppedAspect);
            boolean shouldDestroy = false;
            synchronized (lifecycleLock) {
                if (closed) {
                    shouldDestroy = true;
                } else {
                    lease.api().setConfig(created, this.settings);
                    handle = created;
                    loadState = LoadState.READY;
                }
            }
            if (shouldDestroy) {
                NativeRuntime.enqueueDestroy(created);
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

    void updateSettings(Live2DSettings updated) {
        boolean updatedNative = false;
        try (NativeRuntime.NativeLease lease = NativeRuntime.acquireLease()) {
            synchronized (lifecycleLock) {
                this.settings = updated;
                if (!closed && !handle.equals(MemorySegment.NULL) && lease != null) {
                    lease.api().setConfig(handle, updated);
                    updatedNative = true;
                }
            }
        }
        if (updatedNative) {
            forceRedraw = true;
        }
    }

    static void probeAspectRatiosAsync(String modelId, Consumer<Live2DModelMetrics.AspectRatios> onReady) {
        if (modelId == null || modelId.isBlank()) return;
        String normalizedId = ModelSource.normalizeId(modelId);
        var existing = Live2DModelMetrics.cached(normalizedId);
        if (existing != null) {
            if (onReady != null) onReady.accept(existing);
            return;
        }
        if (!NativeRuntime.isReady()) return;

        var callbacks = new CopyOnWriteArrayList<Consumer<Live2DModelMetrics.AspectRatios>>();
        if (onReady != null) callbacks.add(onReady);
        var active = IN_FLIGHT_PROBES.putIfAbsent(normalizedId, callbacks);
        if (active != null) {
            if (onReady != null) {
                active.add(onReady);
                var resolved = Live2DModelMetrics.cached(normalizedId);
                if (resolved != null && active.remove(onReady)) {
                    onReady.accept(resolved);
                }
            }
            return;
        }

        Thread.ofVirtual().name("FancyL2D Metrics probe").start(() -> {
            Live2DModelMetrics.AspectRatios resolved = null;
            try (NativeRuntime.NativeLease lease = NativeRuntime.acquireLease()) {
                if (lease == null) return;
                var source = ModelSource.resolve(Live2DPaths.modelsDir(), normalizedId);
                Path modelDir = source.resolveDirectoryForNative();
                Live2DModelMetrics.AspectRatios probed = lease.api().probeAspectRatio(modelDir, source.fileName());
                if (probed == null) {
                    FancyL2D.LOGGER.warn("Could not probe aspect ratio for {} ({}): {}",
                        normalizedId, source.fileName(), lease.api().lastError());
                    return;
                }
                Live2DModelMetrics.record(normalizedId, probed.canvas(), probed.cropped());
                resolved = Live2DModelMetrics.cached(normalizedId);
            } catch (IOException | RuntimeException | LinkageError failure) {
                FancyL2D.LOGGER.warn("Could not probe Live2D model metrics for {}", normalizedId, failure);
            } finally {
                var waiters = IN_FLIGHT_PROBES.remove(normalizedId);
                if (resolved != null && waiters != null && !waiters.isEmpty()) {
                    var result = resolved;
                    Minecraft mc = Minecraft.getInstance();
                    if (mc != null) {
                        mc.execute(() -> {
                            for (var cb : waiters) {
                                if (cb != null) cb.accept(result);
                            }
                        });
                    }
                }
            }
        });
    }

    void setAnimating(boolean running) {
        if (running && !this.animating) {
            this.lastRenderNanos = System.nanoTime();
        }
        this.animating = running;
    }

    void startEntrance(int fromX, int fromY, int durationMs) {
        try (NativeRuntime.NativeLease lease = NativeRuntime.acquireLease()) {
            if (lease == null) return;
            synchronized (lifecycleLock) {
                if (closed || handle.equals(MemorySegment.NULL)) return;
                lease.api().startEntrance(handle, fromX, fromY, durationMs);
            }
        }
    }

    void setDragging(float x, float y) {
        try (NativeRuntime.NativeLease lease = NativeRuntime.acquireLease()) {
            if (lease == null) return;
            synchronized (lifecycleLock) {
                if (closed || handle.equals(MemorySegment.NULL)) return;
                lease.api().setDragging(handle, x, y);
            }
        }
    }

    boolean onTap(float x, float y) {
        try (NativeRuntime.NativeLease lease = NativeRuntime.acquireLease()) {
            if (lease == null) return false;
            synchronized (lifecycleLock) {
                if (closed || handle.equals(MemorySegment.NULL)) return false;
                return lease.api().onTap(handle, x, y);
            }
        }
    }

    boolean triggerReaction() {
        try (NativeRuntime.NativeLease lease = NativeRuntime.acquireLease()) {
            if (lease == null) return false;
            synchronized (lifecycleLock) {
                if (closed || handle.equals(MemorySegment.NULL)) return false;
                return lease.api().triggerReaction(handle);
            }
        }
    }

    boolean playMotion(String group, int index) {
        try (NativeRuntime.NativeLease lease = NativeRuntime.acquireLease()) {
            if (lease == null) return false;
            synchronized (lifecycleLock) {
                if (closed || handle.equals(MemorySegment.NULL)) return false;
                return lease.api().playMotion(handle, group, index);
            }
        }
    }

    boolean setExpression(String name) {
        try (NativeRuntime.NativeLease lease = NativeRuntime.acquireLease()) {
            if (lease == null) return false;
            synchronized (lifecycleLock) {
                if (closed || handle.equals(MemorySegment.NULL)) return false;
                return lease.api().setExpression(handle, name);
            }
        }
    }

    boolean renderAndDraw(GuiGraphicsExtractor graphics, int x, int y, int width, int height,
                          int surfaceWidth, int surfaceHeight, float opacity) {
        RenderSystem.assertOnRenderThread();
        NativeRuntime.drainPendingDestroys();
        if (surfaceWidth <= 0 || surfaceHeight <= 0 || width <= 0 || height <= 0) {
            return false;
        }

        try (NativeRuntime.NativeLease lease = NativeRuntime.acquireLease()) {
            if (lease == null) return false;
            MemorySegment h;
            NativeGpuTexture tex;
            synchronized (lifecycleLock) {
                if (closed || loadState != LoadState.READY || handle.equals(MemorySegment.NULL)) {
                    return false;
                }
                h = handle;
                if (gpuTexture == null) {
                    gpuTexture = new NativeGpuTexture();
                }
                tex = gpuTexture;
            }

            Fl2dNative api = lease.api();
            if (surfaceWidth != fboWidth || surfaceHeight != fboHeight || !tex.isReady()) {
                int texId = api.resizeFbo(h, surfaceWidth, surfaceHeight);
                if (texId == 0) {
                    FancyL2D.LOGGER.warn("fl2d_resize_fbo failed for {}: {}", settings.model(), api.lastError());
                    loadState = LoadState.FAILED;
                    return false;
                }
                // Invalidate Blaze3D's texture binding cache in case the driver recycled the GL texture ID.
                GlStateManager._activeTexture(GL_TEXTURE0);
                GlStateManager._bindTexture(0);
                tex.wrap(texId, surfaceWidth, surfaceHeight);
                fboWidth = surfaceWidth;
                fboHeight = surfaceHeight;
                renderedOnce = false;
            }

            Live2DSettings currentSettings = this.settings;
            long now = System.nanoTime();
            boolean redrawNow = forceRedraw;
            boolean frameDue = !renderedOnce || redrawNow
                || (animating && (currentSettings.fps() <= 0
                    || now - lastRenderNanos >= 1_000_000_000L / Math.max(15, currentSettings.fps())));
            if (frameDue) {
                forceRedraw = false;
                float dt = renderedOnce
                    ? (float) Math.clamp((now - lastRenderNanos) / 1_000_000_000.0, 0.0, 0.1)
                    : 0.0f;
                lastRenderNanos = now;
                api.update(h, dt);
                int renderRc = api.render(h);
                if (renderRc > 0) {
                    // Progressive texture upload is still in progress; retry next frame.
                    return false;
                }
                if (renderRc < 0) {
                    if (lastRenderErrorLogNanos == 0L
                        || now - lastRenderErrorLogNanos >= RENDER_ERROR_LOG_INTERVAL_NANOS) {
                        lastRenderErrorLogNanos = now;
                        FancyL2D.LOGGER.warn("fl2d_render failed for {} (code {}): {}",
                            currentSettings.model(), renderRc, api.lastError());
                    }
                    if (!renderedOnce) {
                        loadState = LoadState.FAILED;
                        return false;
                    }
                } else {
                    renderedOnce = true;
                }
            }

            int alpha = Math.round(Math.clamp(opacity, 0.0f, 1.0f) * 255.0f);
            if (alpha <= 0) {
                return true;
            }
            int color = (alpha << 24) | (alpha << 16) | (alpha << 8) | alpha;
            // Flip V from OpenGL bottom-up coordinates to GUI top-down coordinates.
            graphics.blit(
                RenderPipelines.GUI_TEXTURED_PREMULTIPLIED_ALPHA,
                tex.identifier(),
                x, y,
                0.0f, (float) fboHeight,
                width, height,
                fboWidth, -fboHeight,
                fboWidth, fboHeight,
                color
            );
            return true;
        }
    }

    private static void destroyHandleSafely(MemorySegment h) {
        if (h == null || h.equals(MemorySegment.NULL)) return;
        if (RenderSystem.isOnRenderThread()) {
            try (NativeRuntime.NativeLease lease = NativeRuntime.acquireLease()) {
                if (lease == null) return;
                lease.api().destroyModel(h);
                GlStateManager._activeTexture(GL_TEXTURE0);
                GlStateManager._bindTexture(0);
            }
        } else {
            NativeRuntime.enqueueDestroy(h);
        }
    }

    @Override
    public void close() {
        MemorySegment toDestroy;
        NativeGpuTexture texToDispose;
        synchronized (lifecycleLock) {
            if (closed) return;
            closed = true;
            toDestroy = handle;
            handle = MemorySegment.NULL;
            texToDispose = gpuTexture;
            gpuTexture = null;
        }
        if (texToDispose != null) {
            if (RenderSystem.isOnRenderThread()) {
                texToDispose.dispose();
            } else {
                Minecraft.getInstance().execute(texToDispose::dispose);
            }
        }
        destroyHandleSafely(toDestroy);
    }
}
