package com.aurelith.fancyl2d.client;

import com.aurelith.fancyl2d.FancyL2D;
import com.mojang.blaze3d.opengl.GlStateManager;
import com.mojang.blaze3d.systems.RenderSystem;
import java.io.IOException;
import java.lang.foreign.MemorySegment;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.locks.ReentrantReadWriteLock;
import net.minecraft.client.Minecraft;
import org.lwjgl.glfw.GLFW;

final class NativeRuntime {
    private static final int GL_TEXTURE0 = 33984;
    private static final long FAILURE_POLL_INTERVAL_NANOS = 1_000_000_000L;
    private static final long FAILURE_RETRY_COOLDOWN_NANOS = 60_000_000_000L;

    private enum State { UNINITIALIZED, READY, FAILED, UNSUPPORTED }

    private static final ReentrantReadWriteLock RUNTIME_LOCK = new ReentrantReadWriteLock();
    private static final ConcurrentLinkedQueue<MemorySegment> PENDING_DESTROYS = new ConcurrentLinkedQueue<>();

    private static volatile State state = State.UNINITIALIZED;
    private static volatile Fl2dNative nativeApi;
    private static volatile boolean shuttingDown;

    private static Path failedCorePath;
    private static long failedCoreMtimeMillis = Long.MIN_VALUE;
    private static long failedCoreSize = -1L;
    private static long failedAtNanos;
    private static long lastFailurePollNanos;

    /** Read-lock lease preventing shutdown/library unload while native calls are in flight. */
    static final class NativeLease implements AutoCloseable {
        private final Fl2dNative api;
        private boolean released;

        private NativeLease(Fl2dNative api) {
            this.api = api;
        }

        Fl2dNative api() {
            return api;
        }

        @Override
        public void close() {
            if (!released) {
                released = true;
                RUNTIME_LOCK.readLock().unlock();
            }
        }
    }

    /** Must be called on the Minecraft render thread. */
    static Live2DLoadStatus status() {
        RenderSystem.assertOnRenderThread();
        if (shuttingDown) {
            return Live2DLoadStatus.WAITING;
        }
        return switch (state) {
            case READY -> Live2DLoadStatus.READY;
            case FAILED -> shouldRetryAfterFailure() ? tryInitialize() : Live2DLoadStatus.NATIVE_FAILED;
            case UNSUPPORTED -> Live2DLoadStatus.PLATFORM_UNSUPPORTED;
            case UNINITIALIZED -> tryInitialize();
        };
    }

    private static boolean shouldRetryAfterFailure() {
        long now = System.nanoTime();
        if (now - lastFailurePollNanos < FAILURE_POLL_INTERVAL_NANOS) {
            return false;
        }
        lastFailurePollNanos = now;
        if (now - failedAtNanos >= FAILURE_RETRY_COOLDOWN_NANOS) {
            return true;
        }
        var coreOpt = CubismCoreDownload.installedCore();
        if (coreOpt.isEmpty()) {
            return true;
        }
        Path currentPath = coreOpt.get();
        if (!currentPath.equals(failedCorePath)) {
            return true;
        }
        return readMtimeMillis(currentPath) != failedCoreMtimeMillis
            || readFileSize(currentPath) != failedCoreSize;
    }

    private static void recordFailure(Path corePath) {
        long now = System.nanoTime();
        failedAtNanos = now;
        lastFailurePollNanos = now;
        failedCorePath = corePath;
        failedCoreMtimeMillis = corePath != null ? readMtimeMillis(corePath) : Long.MIN_VALUE;
        failedCoreSize = corePath != null ? readFileSize(corePath) : -1L;
        state = State.FAILED;
    }

    private static void clearFailure() {
        failedCorePath = null;
        failedCoreMtimeMillis = Long.MIN_VALUE;
        failedCoreSize = -1L;
        failedAtNanos = 0L;
        lastFailurePollNanos = 0L;
    }

    private static long readMtimeMillis(Path path) {
        try {
            return Files.getLastModifiedTime(path).toMillis();
        } catch (IOException ignored) {
            return Long.MIN_VALUE;
        }
    }

    private static long readFileSize(Path path) {
        try {
            return Files.size(path);
        } catch (IOException ignored) {
            return -1L;
        }
    }

    private static Live2DLoadStatus tryInitialize() {
        var platformOpt = NativePlatform.detect();
        if (platformOpt.isEmpty()) {
            state = State.UNSUPPORTED;
            FancyL2D.LOGGER.warn("Unsupported OS/architecture for native Live2D: {} / {}",
                System.getProperty("os.name"), System.getProperty("os.arch"));
            return Live2DLoadStatus.PLATFORM_UNSUPPORTED;
        }
        NativePlatform platform = platformOpt.get();

        Live2DLoadStatus coreStatus = CubismCoreDownload.status();
        if (coreStatus != Live2DLoadStatus.READY) {
            clearFailure();
            state = State.UNINITIALIZED;
            return coreStatus;
        }
        var coreOpt = CubismCoreDownload.installedCore();
        if (coreOpt.isEmpty()) {
            clearFailure();
            state = State.UNINITIALIZED;
            return Live2DLoadStatus.WAITING;
        }
        Path corePath = coreOpt.get();

        Fl2dNative loaded = null;
        try {
            Path wrapperPath = NativeLibraryLoader.resolveWrapper(platform, Live2DPaths.nativesDir());
            loaded = Fl2dNative.load(wrapperPath);
            int rc = loaded.init(GLFW.Functions.GetProcAddress, corePath);
            if (rc != 0) {
                String detail = loaded.lastError();
                loaded.close();
                recordFailure(corePath);
                FancyL2D.LOGGER.warn("fl2d_init failed (code {}): {}", rc, detail);
                return Live2DLoadStatus.NATIVE_FAILED;
            }
            var writeLock = RUNTIME_LOCK.writeLock();
            writeLock.lock();
            try {
                if (shuttingDown) {
                    loaded.shutdown();
                    loaded.close();
                    return Live2DLoadStatus.WAITING;
                }
                nativeApi = loaded;
                clearFailure();
                state = State.READY;
            } finally {
                writeLock.unlock();
            }
            FancyL2D.LOGGER.info("Initialized native Live2D runtime ({}, module={}, wrapper={}, core={})",
                platform.id(), Fl2dNative.class.getModule(), wrapperPath, corePath);
            return Live2DLoadStatus.READY;
        } catch (IOException | RuntimeException | LinkageError failure) {
            if (loaded != null) {
                try {
                    loaded.close();
                } catch (RuntimeException ignored) {
                    // Preserve original failure.
                }
            }
            recordFailure(corePath);
            FancyL2D.LOGGER.warn("Failed to initialize native Live2D runtime ({})", platform.id(), failure);
            return Live2DLoadStatus.NATIVE_FAILED;
        }
    }

    static boolean isReady() {
        return !shuttingDown && state == State.READY && nativeApi != null;
    }

    static NativeLease acquireLease() {
        if (shuttingDown) {
            return null;
        }
        var readLock = RUNTIME_LOCK.readLock();
        readLock.lock();
        Fl2dNative current = nativeApi;
        if (shuttingDown || state != State.READY || current == null) {
            readLock.unlock();
            return null;
        }
        return new NativeLease(current);
    }

    static void enqueueDestroy(MemorySegment handle) {
        if (handle == null || handle.equals(MemorySegment.NULL)) {
            return;
        }
        PENDING_DESTROYS.add(handle);
        Minecraft mc = Minecraft.getInstance();
        if (mc != null) {
            mc.execute(NativeRuntime::drainPendingDestroys);
        }
    }

    static void drainPendingDestroys() {
        if (!RenderSystem.isOnRenderThread()) {
            return;
        }
        try (NativeLease lease = acquireLease()) {
            if (lease == null) {
                return;
            }
            boolean destroyedAny = false;
            MemorySegment pending;
            while ((pending = PENDING_DESTROYS.poll()) != null) {
                if (!pending.equals(MemorySegment.NULL)) {
                    lease.api().destroyModel(pending);
                    destroyedAny = true;
                }
            }
            if (destroyedAny) {
                GlStateManager._activeTexture(GL_TEXTURE0);
                GlStateManager._bindTexture(0);
            }
        }
    }

    /** Must be called on the render thread after all native models are destroyed. */
    static void shutdown() {
        shuttingDown = true;
        var writeLock = RUNTIME_LOCK.writeLock();
        writeLock.lock();
        try {
            Fl2dNative current = nativeApi;
            nativeApi = null;
            if (current != null) {
                try {
                    if (RenderSystem.isOnRenderThread()) {
                        MemorySegment pending;
                        while ((pending = PENDING_DESTROYS.poll()) != null) {
                            if (!pending.equals(MemorySegment.NULL)) {
                                current.destroyModel(pending);
                            }
                        }
                        current.shutdown();
                    } else {
                        PENDING_DESTROYS.clear();
                    }
                } catch (RuntimeException | LinkageError failure) {
                    FancyL2D.LOGGER.warn("Error shutting down native Live2D runtime", failure);
                } finally {
                    current.close();
                }
            } else {
                PENDING_DESTROYS.clear();
            }
            if (state == State.READY) {
                state = State.UNINITIALIZED;
            }
        } finally {
            writeLock.unlock();
        }
    }

    private NativeRuntime() {}
}
