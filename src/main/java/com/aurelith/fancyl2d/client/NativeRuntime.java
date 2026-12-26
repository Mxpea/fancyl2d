package com.aurelith.fancyl2d.client;

import com.aurelith.fancyl2d.FancyL2D;
import com.mojang.blaze3d.systems.RenderSystem;
import java.io.IOException;
import java.nio.file.Path;
import org.lwjgl.glfw.GLFW;

final class NativeRuntime {
    private enum State { UNINITIALIZED, READY, FAILED, UNSUPPORTED }

    private static State state = State.UNINITIALIZED;
    private static Fl2dNative nativeApi;

    /** Must be called on the Minecraft render thread. */
    static Live2DLoadStatus status() {
        RenderSystem.assertOnRenderThread();
        return switch (state) {
            case READY -> Live2DLoadStatus.READY;
            case FAILED -> Live2DLoadStatus.NATIVE_FAILED;
            case UNSUPPORTED -> Live2DLoadStatus.PLATFORM_UNSUPPORTED;
            case UNINITIALIZED -> tryInitialize();
        };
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
            return coreStatus;
        }
        var coreOpt = CubismCoreDownload.installedCore();
        if (coreOpt.isEmpty()) {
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
                state = State.FAILED;
                FancyL2D.LOGGER.warn("fl2d_init failed (code {}): {}", rc, detail);
                return Live2DLoadStatus.NATIVE_FAILED;
            }
            nativeApi = loaded;
            state = State.READY;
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
            state = State.FAILED;
            FancyL2D.LOGGER.warn("Failed to initialize native Live2D runtime ({})", platform.id(), failure);
            return Live2DLoadStatus.NATIVE_FAILED;
        }
    }

    static boolean isReady() {
        return state == State.READY && nativeApi != null;
    }

    static Fl2dNative api() {
        Fl2dNative current = nativeApi;
        if (state != State.READY || current == null) {
            throw new IllegalStateException("Native Live2D runtime is not ready (state=" + state + ")");
        }
        return current;
    }

    /** Must be called on the render thread after all native models are destroyed. */
    static void shutdown() {
        Fl2dNative current = nativeApi;
        nativeApi = null;
        if (current != null) {
            try {
                if (RenderSystem.isOnRenderThread()) {
                    current.shutdown();
                }
            } catch (RuntimeException | LinkageError failure) {
                FancyL2D.LOGGER.warn("Error shutting down native Live2D runtime", failure);
            } finally {
                current.close();
            }
        }
        if (state == State.READY) {
            state = State.UNINITIALIZED;
        }
    }

    private NativeRuntime() {}
}
