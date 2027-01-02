package com.aurelith.fancyl2d.client;

import static org.junit.jupiter.api.Assertions.*;

import java.io.IOException;
import java.lang.foreign.Arena;
import java.lang.foreign.MemoryLayout;
import java.lang.foreign.MemorySegment;
import java.lang.foreign.ValueLayout;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.NoSuchAlgorithmException;
import java.util.Optional;
import java.util.concurrent.atomic.AtomicReference;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;
import org.junit.jupiter.api.Assumptions;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.lwjgl.glfw.GLFW;

class NativeLayerTest {
    private static final Path REAL_SDK_ZIP = Path.of(
        "C:\\Users\\Lenovo\\.gemini\\antigravity\\brain\\145b920b-0bd8-4aca-8548-db3aae010427\\scratch\\CubismSdkForNative-5-r.6.zip");
    private static final Path REAL_WIN_CORE = Path.of(
        "C:\\Users\\Lenovo\\.gemini\\antigravity\\brain\\145b920b-0bd8-4aca-8548-db3aae010427\\scratch\\sdk-core\\Core\\dll\\windows\\x86_64\\Live2DCubismCore.dll");

    @TempDir Path temporary;

    @Test void detectsSupportedAndUnsupportedPlatforms() {
        assertEquals(Optional.of(NativePlatform.WINDOWS_X64), NativePlatform.detect("Windows 11", "amd64"));
        assertEquals(Optional.of(NativePlatform.WINDOWS_X64), NativePlatform.detect("Windows 10", "x86_64"));
        assertEquals(Optional.empty(), NativePlatform.detect("Windows 11", "aarch64"));
        assertEquals(Optional.empty(), NativePlatform.detect("Windows 10", "x86"));

        assertEquals(Optional.of(NativePlatform.LINUX_X64), NativePlatform.detect("Linux", "amd64"));
        assertEquals(Optional.of(NativePlatform.LINUX_X64), NativePlatform.detect("Linux", "x86_64"));
        assertEquals(Optional.empty(), NativePlatform.detect("Linux", "aarch64"));

        assertEquals(Optional.of(NativePlatform.MACOS_UNIVERSAL), NativePlatform.detect("Mac OS X", "x86_64"));
        assertEquals(Optional.of(NativePlatform.MACOS_UNIVERSAL), NativePlatform.detect("Mac OS X", "aarch64"));
        assertEquals(Optional.of(NativePlatform.MACOS_UNIVERSAL), NativePlatform.detect("Darwin", "arm64"));

        assertEquals(Optional.empty(), NativePlatform.detect("SunOS", "sparc"));
    }

    @Test void configLayoutMatchesNativeStruct() {
        assertEquals(28L, Fl2dNative.CONFIG_LAYOUT.byteSize());
        assertEquals(0L, Fl2dNative.CONFIG_LAYOUT.byteOffset(MemoryLayout.PathElement.groupElement("scale")));
        assertEquals(4L, Fl2dNative.CONFIG_LAYOUT.byteOffset(MemoryLayout.PathElement.groupElement("follow")));
        assertEquals(8L, Fl2dNative.CONFIG_LAYOUT.byteOffset(MemoryLayout.PathElement.groupElement("sway")));
        assertEquals(12L, Fl2dNative.CONFIG_LAYOUT.byteOffset(MemoryLayout.PathElement.groupElement("blinks_per_minute")));
        assertEquals(16L, Fl2dNative.CONFIG_LAYOUT.byteOffset(MemoryLayout.PathElement.groupElement("idle")));
        assertEquals(20L, Fl2dNative.CONFIG_LAYOUT.byteOffset(MemoryLayout.PathElement.groupElement("interactive")));
        assertEquals(24L, Fl2dNative.CONFIG_LAYOUT.byteOffset(MemoryLayout.PathElement.groupElement("auto_crop")));

        var settings = new Live2DSettings("builtin:aurelith", 1.25, 0.5, false, 0.4, 90, 22.5, true, true);
        var noCrop = new Live2DSettings("builtin:aurelith", 1.0, 0.65, true, 0.0, 60, 15.0, false, false);
        try (Arena arena = Arena.ofConfined()) {
            MemorySegment seg = arena.allocate(Fl2dNative.CONFIG_LAYOUT);
            settings.writeToNativeConfig(seg);
            assertEquals(1.25f, seg.get(ValueLayout.JAVA_FLOAT, 0L));
            assertEquals(0.5f, seg.get(ValueLayout.JAVA_FLOAT, 4L));
            assertEquals(0.4f, seg.get(ValueLayout.JAVA_FLOAT, 8L));
            assertEquals(22.5f, seg.get(ValueLayout.JAVA_FLOAT, 12L));
            assertEquals(0, seg.get(ValueLayout.JAVA_INT, 16L));
            assertEquals(1, seg.get(ValueLayout.JAVA_INT, 20L));
            assertEquals(1, seg.get(ValueLayout.JAVA_INT, 24L));

            noCrop.writeToNativeConfig(seg);
            assertEquals(0, seg.get(ValueLayout.JAVA_INT, 24L));
        }
    }

    @Test void prefersManagedCoreAndFallsBackToManualPlacement() throws IOException {
        Path configRoot = temporary.resolve("config");
        Path manual = Live2DPaths.manualCoreFile(configRoot, NativePlatform.WINDOWS_X64);
        Path managed = Live2DPaths.managedCoreFile(configRoot, NativePlatform.WINDOWS_X64);
        assertTrue(CubismCoreDownload.findInstalled(configRoot, NativePlatform.WINDOWS_X64).isEmpty());

        Files.createDirectories(manual.getParent());
        Files.writeString(manual, "manual");
        assertEquals(Optional.of(manual), CubismCoreDownload.findInstalled(configRoot, NativePlatform.WINDOWS_X64));

        Files.createDirectories(managed.getParent());
        Files.writeString(managed, "managed");
        assertEquals(Optional.of(managed), CubismCoreDownload.findInstalled(configRoot, NativePlatform.WINDOWS_X64));
    }

    @Test void rejectsBadZipAndCoreHashes() throws IOException, NoSuchAlgorithmException {
        Path fakeZip = temporary.resolve("fake.zip");
        try (ZipOutputStream zos = new ZipOutputStream(Files.newOutputStream(fakeZip))) {
            zos.putNextEntry(new ZipEntry(NativePlatform.WINDOWS_X64.sdkZipEntry()));
            zos.write(new byte[]{1, 2, 3, 4});
            zos.closeEntry();
        }
        String zipHash = CubismCoreDownload.sha256File(fakeZip);
        Path out = temporary.resolve("out").resolve("Live2DCubismCore.dll");

        assertThrows(IOException.class,
            () -> CubismCoreDownload.extractVerifiedCore(fakeZip, "0".repeat(64), NativePlatform.WINDOWS_X64, out));
        assertFalse(Files.exists(out));

        assertThrows(IOException.class,
            () -> CubismCoreDownload.extractVerifiedCore(fakeZip, zipHash, NativePlatform.WINDOWS_X64, out));
        assertFalse(Files.exists(out));
    }

    @Test void extractsAndVerifiesAllThreePlatformsFromRealSdkZip() throws IOException, NoSuchAlgorithmException {
        Assumptions.assumeTrue(Files.isRegularFile(REAL_SDK_ZIP), "Official SDK zip not present in scratch");
        for (NativePlatform platform : NativePlatform.values()) {
            Path dest = temporary.resolve("real-core").resolve(platform.id()).resolve(platform.coreFileName());
            CubismCoreDownload.extractVerifiedCore(REAL_SDK_ZIP, CubismCoreDownload.SDK_ZIP_SHA256, platform, dest);
            assertTrue(Files.isRegularFile(dest));
            assertEquals(platform.coreSha256(), CubismCoreDownload.sha256File(dest));
        }
    }

    @Test void extractsBuiltinModelIdempotently() throws IOException {
        Path target = temporary.resolve("builtin");
        Path extracted = ModelSource.extractBuiltinModel(target);
        assertEquals(target, extracted);
        assertTrue(Files.isRegularFile(target.resolve("Aurelith_82L.model3.json")));
        assertTrue(Files.isRegularFile(target.resolve("Aurelith_82L.moc3")));
        assertTrue(Files.isRegularFile(target.resolve("Aurelith_82L.physics3.json")));
        assertTrue(Files.isRegularFile(target.resolve("Aurelith_82L.4096/texture_00.png")));
        // Repeat call succeeds idempotently.
        assertEquals(target, ModelSource.extractBuiltinModel(target));
    }

    @Test void extractsBundledWindowsWrapperAndReusesCache() throws IOException, NoSuchAlgorithmException {
        Path cache = temporary.resolve("natives");
        Path first = NativeLibraryLoader.extractWrapper(NativePlatform.WINDOWS_X64, cache);
        assertTrue(Files.isRegularFile(first));
        assertEquals("fancyl2d_native.dll", first.getFileName().toString());
        Path second = NativeLibraryLoader.extractWrapper(NativePlatform.WINDOWS_X64, cache);
        assertEquals(first, second);
        String expectedHash = CubismCoreDownload.sha256File(first);
        // Corrupt the cached wrapper and verify extraction replaces it cleanly.
        Files.writeString(first, "corrupted");
        Path repaired = NativeLibraryLoader.extractWrapper(NativePlatform.WINDOWS_X64, cache);
        assertEquals(first, repaired);
        assertEquals(expectedHash, CubismCoreDownload.sha256File(repaired));
    }

    @Test void liveFfmGlfwEndToEndOnWindowsX64() throws Exception {
        Assumptions.assumeTrue(NativePlatform.detect().orElse(null) == NativePlatform.WINDOWS_X64);
        Assumptions.assumeTrue(Files.isRegularFile(REAL_WIN_CORE), "Real Live2DCubismCore.dll not present in scratch");

        Path wrapper = NativeLibraryLoader.extractWrapper(NativePlatform.WINDOWS_X64, temporary.resolve("natives"));
        Path modelDir = ModelSource.extractBuiltinModel(temporary.resolve("model"));

        Assumptions.assumeTrue(GLFW.glfwInit(), "GLFW could not initialize in this environment");
        long window = 0L;
        try {
            GLFW.glfwDefaultWindowHints();
            GLFW.glfwWindowHint(GLFW.GLFW_VISIBLE, GLFW.GLFW_FALSE);
            GLFW.glfwWindowHint(GLFW.GLFW_CONTEXT_VERSION_MAJOR, 3);
            GLFW.glfwWindowHint(GLFW.GLFW_CONTEXT_VERSION_MINOR, 3);
            GLFW.glfwWindowHint(GLFW.GLFW_OPENGL_PROFILE, GLFW.GLFW_OPENGL_CORE_PROFILE);
            window = GLFW.glfwCreateWindow(64, 64, "FancyL2D FFM Test", 0L, 0L);
            Assumptions.assumeTrue(window != 0L, "Could not create hidden OpenGL 3.3 Core GLFW window");
            GLFW.glfwMakeContextCurrent(window);

            try (Fl2dNative api = Fl2dNative.load(wrapper)) {
                int rc = api.init(GLFW.Functions.GetProcAddress, REAL_WIN_CORE);
                assertEquals(0, rc, () -> "fl2d_init failed: " + api.lastError());

                AtomicReference<MemorySegment> modelRef = new AtomicReference<>(MemorySegment.NULL);
                AtomicReference<String> loadErr = new AtomicReference<>("");
                Thread vt = Thread.ofVirtual().name("ffm-model-loader").start(() -> {
                    MemorySegment h = api.createModel(modelDir, ModelSource.DEFAULT_FILE);
                    modelRef.set(h);
                    if (h.equals(MemorySegment.NULL)) {
                        loadErr.set(api.lastError());
                    }
                });
                vt.join();

                MemorySegment model = modelRef.get();
                assertFalse(model.equals(MemorySegment.NULL), () -> "createModel failed: " + loadErr.get());

                float canvasAspect = api.getAspectRatio(model, false);
                float croppedAspect = api.getAspectRatio(model, true);
                assertTrue(canvasAspect > 0.99f && canvasAspect < 1.01f, "canvasAspect=" + canvasAspect);
                assertTrue(croppedAspect > 0.55f && croppedAspect < 0.78f && croppedAspect < canvasAspect,
                    "croppedAspect=" + croppedAspect);

                Live2DModelMetrics.AspectRatios probed = api.probeAspectRatio(modelDir, ModelSource.DEFAULT_FILE);
                assertNotNull(probed, () -> "probeAspectRatio failed: " + api.lastError());
                assertEquals(canvasAspect, probed.canvas(), 1e-4f);
                assertEquals(croppedAspect, probed.cropped(), 1e-4f);

                api.setConfig(model, new Live2DSettings("builtin:aurelith", 1.0, 0.65, true, 0.4, 60, 15.0, true, false));
                int texId = api.resizeFbo(model, 256, 256);
                assertTrue(texId != 0, () -> "resizeFbo failed: " + api.lastError());

                api.startEntrance(model, -1, 0, 500);
                api.setDragging(model, 0.4f, -0.2f);
                assertTrue(api.onTap(model, 0.0f, 0.0f));
                assertTrue(api.triggerReaction(model));
                assertFalse(api.playMotion(model, null, -1));
                assertFalse(api.playMotion(model, "TapBody", 0));
                assertFalse(api.playMotion(model, "", 0));
                assertFalse(api.setExpression(model, null));
                assertFalse(api.setExpression(model, "Happy"));
                api.update(model, 0.016f);
                assertEquals(0, api.render(model), () -> "render failed: " + api.lastError());
                assertEquals("", api.lastError());

                api.setConfig(model, new Live2DSettings("builtin:aurelith", 1.0, 0.65, true, 0.0, 60, 15.0, true, true));
                api.update(model, 0.016f);
                assertEquals(0, api.render(model), () -> "auto-crop render failed: " + api.lastError());
                assertEquals("", api.lastError());

                api.destroyModel(model);
                api.shutdown();
            }
        } finally {
            if (window != 0L) GLFW.glfwDestroyWindow(window);
            GLFW.glfwTerminate();
        }
    }
}
