package com.aurelith.fancyl2d.client;

import java.lang.foreign.Arena;
import java.lang.foreign.FunctionDescriptor;
import java.lang.foreign.Linker;
import java.lang.foreign.MemoryLayout;
import java.lang.foreign.MemorySegment;
import java.lang.foreign.StructLayout;
import java.lang.foreign.SymbolLookup;
import java.lang.foreign.ValueLayout;
import java.lang.invoke.MethodHandle;
import java.lang.invoke.VarHandle;
import java.nio.charset.StandardCharsets;
import java.nio.file.Path;
import java.util.concurrent.atomic.AtomicBoolean;

final class Fl2dNative implements AutoCloseable {
    static final StructLayout CONFIG_LAYOUT = MemoryLayout.structLayout(
        ValueLayout.JAVA_FLOAT.withName("scale"),
        ValueLayout.JAVA_FLOAT.withName("follow"),
        ValueLayout.JAVA_FLOAT.withName("sway"),
        ValueLayout.JAVA_FLOAT.withName("blinks_per_minute"),
        ValueLayout.JAVA_INT.withName("idle"),
        ValueLayout.JAVA_INT.withName("interactive"),
        ValueLayout.JAVA_INT.withName("auto_crop")
    );

    private static final VarHandle VH_SCALE = CONFIG_LAYOUT.varHandle(MemoryLayout.PathElement.groupElement("scale"));
    private static final VarHandle VH_FOLLOW = CONFIG_LAYOUT.varHandle(MemoryLayout.PathElement.groupElement("follow"));
    private static final VarHandle VH_SWAY = CONFIG_LAYOUT.varHandle(MemoryLayout.PathElement.groupElement("sway"));
    private static final VarHandle VH_BLINKS_PER_MINUTE =
        CONFIG_LAYOUT.varHandle(MemoryLayout.PathElement.groupElement("blinks_per_minute"));
    private static final VarHandle VH_IDLE = CONFIG_LAYOUT.varHandle(MemoryLayout.PathElement.groupElement("idle"));
    private static final VarHandle VH_INTERACTIVE =
        CONFIG_LAYOUT.varHandle(MemoryLayout.PathElement.groupElement("interactive"));
    private static final VarHandle VH_AUTO_CROP =
        CONFIG_LAYOUT.varHandle(MemoryLayout.PathElement.groupElement("auto_crop"));

    private static final long MAX_ERROR_BYTES = 4096;

    private final Arena libraryArena;
    private final AtomicBoolean closed = new AtomicBoolean(false);

    private final MethodHandle initFn;
    private final MethodHandle createModelFn;
    private final MethodHandle probeAspectRatioFn;
    private final MethodHandle setConfigFn;
    private final MethodHandle getAspectRatioFn;
    private final MethodHandle startEntranceFn;
    private final MethodHandle resizeFboFn;
    private final MethodHandle updateFn;
    private final MethodHandle setDraggingFn;
    private final MethodHandle onTapFn;
    private final MethodHandle triggerReactionFn;
    private final MethodHandle playMotionFn;
    private final MethodHandle setExpressionFn;
    private final MethodHandle renderFn;
    private final MethodHandle destroyModelFn;
    private final MethodHandle shutdownFn;
    private final MethodHandle lastErrorFn;

    private Fl2dNative(Arena arena, SymbolLookup lookup) {
        this.libraryArena = arena;
        Linker linker = Linker.nativeLinker();
        this.initFn = downcall(linker, lookup, "fl2d_init",
            FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.ADDRESS, ValueLayout.ADDRESS));
        this.createModelFn = downcall(linker, lookup, "fl2d_create_model",
            FunctionDescriptor.of(ValueLayout.ADDRESS, ValueLayout.ADDRESS, ValueLayout.ADDRESS));
        this.probeAspectRatioFn = downcall(linker, lookup, "fl2d_probe_aspect_ratio",
            FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.ADDRESS, ValueLayout.ADDRESS,
                ValueLayout.ADDRESS, ValueLayout.ADDRESS));
        this.setConfigFn = downcallVoid(linker, lookup, "fl2d_set_config",
            FunctionDescriptor.ofVoid(ValueLayout.ADDRESS, ValueLayout.ADDRESS));
        this.getAspectRatioFn = downcall(linker, lookup, "fl2d_get_aspect_ratio",
            FunctionDescriptor.of(ValueLayout.JAVA_FLOAT, ValueLayout.ADDRESS, ValueLayout.JAVA_INT));
        this.startEntranceFn = downcallVoid(linker, lookup, "fl2d_start_entrance",
            FunctionDescriptor.ofVoid(ValueLayout.ADDRESS, ValueLayout.JAVA_INT, ValueLayout.JAVA_INT, ValueLayout.JAVA_INT));
        this.resizeFboFn = downcall(linker, lookup, "fl2d_resize_fbo",
            FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.ADDRESS, ValueLayout.JAVA_INT, ValueLayout.JAVA_INT));
        this.updateFn = downcallVoid(linker, lookup, "fl2d_update",
            FunctionDescriptor.ofVoid(ValueLayout.ADDRESS, ValueLayout.JAVA_FLOAT));
        this.setDraggingFn = downcallVoid(linker, lookup, "fl2d_set_dragging",
            FunctionDescriptor.ofVoid(ValueLayout.ADDRESS, ValueLayout.JAVA_FLOAT, ValueLayout.JAVA_FLOAT));
        this.onTapFn = downcall(linker, lookup, "fl2d_on_tap",
            FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.ADDRESS, ValueLayout.JAVA_FLOAT, ValueLayout.JAVA_FLOAT));
        this.triggerReactionFn = downcall(linker, lookup, "fl2d_trigger_reaction",
            FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.ADDRESS));
        this.playMotionFn = downcall(linker, lookup, "fl2d_play_motion",
            FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.ADDRESS, ValueLayout.ADDRESS, ValueLayout.JAVA_INT));
        this.setExpressionFn = downcall(linker, lookup, "fl2d_set_expression",
            FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.ADDRESS, ValueLayout.ADDRESS));
        this.renderFn = downcall(linker, lookup, "fl2d_render",
            FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.ADDRESS));
        this.destroyModelFn = downcallVoid(linker, lookup, "fl2d_destroy_model",
            FunctionDescriptor.ofVoid(ValueLayout.ADDRESS));
        this.shutdownFn = downcallVoid(linker, lookup, "fl2d_shutdown",
            FunctionDescriptor.ofVoid());
        this.lastErrorFn = downcall(linker, lookup, "fl2d_last_error",
            FunctionDescriptor.of(ValueLayout.ADDRESS));
    }

    static Fl2dNative load(Path libraryPath) {
        Arena arena = Arena.ofShared();
        try {
            SymbolLookup lookup = SymbolLookup.libraryLookup(libraryPath.toAbsolutePath().normalize(), arena);
            return new Fl2dNative(arena, lookup);
        } catch (RuntimeException | LinkageError failure) {
            arena.close();
            throw failure;
        }
    }

    static void writeConfig(MemorySegment segment, float scale, float follow, float sway,
                            float blinksPerMinute, boolean idle, boolean interactive, boolean autoCrop) {
        VH_SCALE.set(segment, 0L, scale);
        VH_FOLLOW.set(segment, 0L, follow);
        VH_SWAY.set(segment, 0L, sway);
        VH_BLINKS_PER_MINUTE.set(segment, 0L, blinksPerMinute);
        VH_IDLE.set(segment, 0L, idle ? 1 : 0);
        VH_INTERACTIVE.set(segment, 0L, interactive ? 1 : 0);
        VH_AUTO_CROP.set(segment, 0L, autoCrop ? 1 : 0);
    }

    int init(long glGetProcAddress, Path coreLibPath) {
        if (glGetProcAddress == 0L) {
            throw new IllegalArgumentException("glGetProcAddress function pointer is 0");
        }
        try (Arena call = Arena.ofConfined()) {
            MemorySegment pathSeg = call.allocateFrom(coreLibPath.toAbsolutePath().normalize().toString(),
                StandardCharsets.UTF_8);
            return (int) initFn.invokeExact(MemorySegment.ofAddress(glGetProcAddress), pathSeg);
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    MemorySegment createModel(Path modelDir, String modelJsonName) {
        try (Arena call = Arena.ofConfined()) {
            MemorySegment dirSeg = call.allocateFrom(modelDir.toAbsolutePath().normalize().toString(),
                StandardCharsets.UTF_8);
            MemorySegment nameSeg = call.allocateFrom(modelJsonName, StandardCharsets.UTF_8);
            return (MemorySegment) createModelFn.invokeExact(dirSeg, nameSeg);
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    Live2DModelMetrics.AspectRatios probeAspectRatio(Path modelDir, String modelJsonName) {
        try (Arena call = Arena.ofConfined()) {
            MemorySegment dirSeg = call.allocateFrom(modelDir.toAbsolutePath().normalize().toString(),
                StandardCharsets.UTF_8);
            MemorySegment nameSeg = call.allocateFrom(modelJsonName, StandardCharsets.UTF_8);
            MemorySegment canvasOut = call.allocate(ValueLayout.JAVA_FLOAT);
            MemorySegment croppedOut = call.allocate(ValueLayout.JAVA_FLOAT);
            int rc = (int) probeAspectRatioFn.invokeExact(dirSeg, nameSeg, canvasOut, croppedOut);
            if (rc != 0) {
                return null;
            }
            float canvas = canvasOut.get(ValueLayout.JAVA_FLOAT, 0L);
            float cropped = croppedOut.get(ValueLayout.JAVA_FLOAT, 0L);
            if (!Float.isFinite(canvas) || canvas <= 0.0f) {
                return null;
            }
            float safeCropped = (Float.isFinite(cropped) && cropped > 0.0f) ? cropped : canvas;
            return new Live2DModelMetrics.AspectRatios(canvas, safeCropped);
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    void setConfig(MemorySegment handle, Live2DSettings settings) {
        try (Arena call = Arena.ofConfined()) {
            MemorySegment cfg = call.allocate(CONFIG_LAYOUT);
            settings.writeToNativeConfig(cfg);
            setConfigFn.invokeExact(handle, cfg);
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    float getAspectRatio(MemorySegment handle, boolean autoCrop) {
        try {
            return (float) getAspectRatioFn.invokeExact(handle, autoCrop ? 1 : 0);
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    void startEntrance(MemorySegment handle, int fromX, int fromY, int durationMs) {
        try {
            startEntranceFn.invokeExact(handle, fromX, fromY, durationMs);
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    int resizeFbo(MemorySegment handle, int width, int height) {
        try {
            return (int) resizeFboFn.invokeExact(handle, width, height);
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    void update(MemorySegment handle, float deltaSeconds) {
        try {
            updateFn.invokeExact(handle, deltaSeconds);
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    void setDragging(MemorySegment handle, float x, float y) {
        try {
            setDraggingFn.invokeExact(handle, x, y);
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    boolean onTap(MemorySegment handle, float x, float y) {
        try {
            return ((int) onTapFn.invokeExact(handle, x, y)) != 0;
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    boolean triggerReaction(MemorySegment handle) {
        try {
            return ((int) triggerReactionFn.invokeExact(handle)) != 0;
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    boolean playMotion(MemorySegment handle, String group, int index) {
        try {
            if (group == null) {
                return ((int) playMotionFn.invokeExact(handle, MemorySegment.NULL, index)) != 0;
            }
            try (Arena call = Arena.ofConfined()) {
                MemorySegment groupSeg = call.allocateFrom(group, StandardCharsets.UTF_8);
                return ((int) playMotionFn.invokeExact(handle, groupSeg, index)) != 0;
            }
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    boolean setExpression(MemorySegment handle, String name) {
        try {
            if (name == null || name.isEmpty()) {
                return ((int) setExpressionFn.invokeExact(handle, MemorySegment.NULL)) != 0;
            }
            try (Arena call = Arena.ofConfined()) {
                MemorySegment nameSeg = call.allocateFrom(name, StandardCharsets.UTF_8);
                return ((int) setExpressionFn.invokeExact(handle, nameSeg)) != 0;
            }
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    int render(MemorySegment handle) {
        try {
            return (int) renderFn.invokeExact(handle);
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    void destroyModel(MemorySegment handle) {
        try {
            destroyModelFn.invokeExact(handle);
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    void shutdown() {
        try {
            shutdownFn.invokeExact();
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    String lastError() {
        try {
            MemorySegment ptr = (MemorySegment) lastErrorFn.invokeExact();
            if (ptr.equals(MemorySegment.NULL)) return "";
            return ptr.reinterpret(MAX_ERROR_BYTES).getString(0, StandardCharsets.UTF_8);
        } catch (Throwable t) {
            throw propagate(t);
        }
    }

    @Override
    public void close() {
        if (closed.compareAndSet(false, true)) {
            libraryArena.close();
        }
    }

    private static MethodHandle downcall(Linker linker, SymbolLookup lookup, String symbol, FunctionDescriptor desc) {
        MemorySegment address = lookup.find(symbol)
            .orElseThrow(() -> new UnsatisfiedLinkError("Missing native symbol: " + symbol));
        return linker.downcallHandle(address, desc);
    }

    private static MethodHandle downcallVoid(Linker linker, SymbolLookup lookup, String symbol, FunctionDescriptor desc) {
        return downcall(linker, lookup, symbol, desc);
    }

    private static RuntimeException propagate(Throwable t) {
        if (t instanceof RuntimeException re) return re;
        if (t instanceof Error err) throw err;
        return new RuntimeException("FFM invocation failed", t);
    }
}
