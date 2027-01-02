package com.aurelith.fancyl2d.client;

import static org.junit.jupiter.api.Assertions.*;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.HashSet;
import java.util.List;
import java.util.Random;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

class Live2DConfigTest {
    @TempDir Path temporary;

    @Test void oldAndMalformedValuesUseDefaults() {
        var defaults = Live2DSettings.DEFAULT;
        assertEquals(0, Live2DSettings.number(null, defaults.sway(), 0, 1));
        assertEquals(0.65, Live2DSettings.number("NaN", defaults.follow(), 0, 1));
        assertEquals(60, Live2DSettings.frameRate(null, defaults.fps()));
        assertEquals(60, Live2DSettings.frameRate("abc", defaults.fps()));
    }

    @Test void limitsSwayAndFrameRate() {
        assertEquals(0, Live2DSettings.number("-1", 0, 0, 1));
        assertEquals(1, Live2DSettings.number("1.5", 0, 0, 1));
        assertEquals(Live2DSettings.UNLIMITED_FPS, Live2DSettings.frameRate("0", 60));
        assertEquals(Live2DSettings.UNLIMITED_FPS, Live2DSettings.frameRate(" 0 ", 60));
        assertEquals(15, Live2DSettings.frameRate("1", 60));
        assertEquals(120, Live2DSettings.frameRate(" 240 ", 60));
    }

    @Test void resolvesContainedFilesAndRejectsOtherPaths() throws IOException {
        Path root = Files.createDirectory(temporary.resolve("models")).toRealPath();
        Path nested = Files.createDirectory(root.resolve("Dragon"));
        Path model = Files.createFile(nested.resolve("Blue Dragon.model3.json"));
        Path outside = Files.createFile(temporary.resolve("outside.json"));
        assertEquals(model.toRealPath(), ContainedFile.resolve(root, "Dragon/Blue Dragon.model3.json"));
        assertEquals(model.toRealPath(), ContainedFile.resolve(root, "Dragon\\Blue Dragon.model3.json"));
        for (String invalid : new String[]{
            "../outside.json",
            "Dragon\\..\\..\\outside.json",
            outside.toString(),
            "C:outside.json",
            "\\Dragon\\Blue Dragon.model3.json",
            "\\\\server\\share\\outside.json",
            "Dragon",
            "missing.json"
        }) {
            assertThrows(IOException.class, () -> ContainedFile.resolve(root, invalid), invalid);
        }
    }

    @Test void dialogueModeParsesWithSequentialDefault() {
        assertEquals(DialoguePlaybackMode.SEQUENTIAL, DialoguePlaybackMode.fromId(null));
        assertEquals(DialoguePlaybackMode.SEQUENTIAL, DialoguePlaybackMode.fromId("unknown"));
        assertEquals(DialoguePlaybackMode.SEQUENTIAL, DialoguePlaybackMode.fromId("sequential"));
        assertEquals(DialoguePlaybackMode.RANDOM, DialoguePlaybackMode.fromId("random"));
        assertEquals(DialoguePlaybackMode.RANDOM, DialoguePlaybackMode.fromId(" RANDOM "));
    }

    @Test void dialogueLinesFilterBlanksAndRoundTrip() {
        assertEquals(List.of(), Live2DDialogue.parseLines(null));
        assertEquals(List.of(), Live2DDialogue.parseLines("  \n\r\n\t "));

        var parsed = Live2DDialogue.parseLines("  你好世界 \r\n\r\nHello!\r  Line 3  \n");
        assertEquals(List.of("你好世界", "Hello!", "Line 3"), parsed);
        assertEquals("你好世界\nHello!\nLine 3", Live2DDialogue.joinLines(parsed));
        assertEquals(parsed, Live2DDialogue.parseLines(Live2DDialogue.joinLines(parsed)));
        assertEquals("", Live2DDialogue.joinLines(List.of()));
    }

    @Test void dialogueDurationClampsAndFallsBack() {
        assertEquals(Live2DDialogue.DEFAULT_DURATION_SEC,
            Live2DDialogue.durationSeconds(null, Live2DDialogue.DEFAULT_DURATION_SEC));
        assertEquals(Live2DDialogue.DEFAULT_DURATION_SEC,
            Live2DDialogue.durationSeconds("NaN", Live2DDialogue.DEFAULT_DURATION_SEC));
        assertEquals(Live2DDialogue.MIN_DURATION_SEC,
            Live2DDialogue.durationSeconds("0.1", Live2DDialogue.DEFAULT_DURATION_SEC));
        assertEquals(Live2DDialogue.MAX_DURATION_SEC,
            Live2DDialogue.durationSeconds("99", Live2DDialogue.DEFAULT_DURATION_SEC));
        assertEquals(4.25, Live2DDialogue.durationSeconds("4.25", Live2DDialogue.DEFAULT_DURATION_SEC));
    }

    @Test void dialogueSelectionSequentialAndNonRepeatingRandom() {
        var state = new Live2DDialogue.State();
        var rng = new Random(42L);
        var lines = List.of("A", "B", "C");

        assertNull(state.trigger(List.of(), DialoguePlaybackMode.SEQUENTIAL, 3.5, 0L, rng));

        assertEquals("A", state.trigger(lines, DialoguePlaybackMode.SEQUENTIAL, 3.5, 0L, rng));
        assertEquals("B", state.trigger(lines, DialoguePlaybackMode.SEQUENTIAL, 3.5, 0L, rng));
        assertEquals("C", state.trigger(lines, DialoguePlaybackMode.SEQUENTIAL, 3.5, 0L, rng));
        assertEquals("A", state.trigger(lines, DialoguePlaybackMode.SEQUENTIAL, 3.5, 0L, rng));

        var randomState = new Live2DDialogue.State();
        var seen = new HashSet<String>();
        String prev = null;
        for (int i = 0; i < 50; i++) {
            String next = randomState.trigger(lines, DialoguePlaybackMode.RANDOM, 3.5, i * 1_000_000L, rng);
            assertNotNull(next);
            if (prev != null) {
                assertNotEquals(prev, next, "RANDOM must avoid immediate repeat when >1 line exists");
            }
            seen.add(next);
            prev = next;
        }
        assertTrue(seen.size() >= 2, "RANDOM should visit multiple lines");

        var singleState = new Live2DDialogue.State();
        assertEquals("Only", singleState.trigger(List.of("Only"), DialoguePlaybackMode.RANDOM, 3.5, 0L, rng));
        assertEquals("Only", singleState.trigger(List.of("Only"), DialoguePlaybackMode.RANDOM, 3.5, 100L, rng));
    }

    @Test void dialogueAlphaEnvelopeAndExpiry() {
        assertEquals(0.0f, Live2DDialogue.alpha(-0.1, 3.5));
        assertEquals(0.0f, Live2DDialogue.alpha(0.0, 3.5));
        float midFadeIn = Live2DDialogue.alpha(0.09, 3.5);
        assertTrue(midFadeIn > 0.0f && midFadeIn < 1.0f);
        assertEquals(1.0f, Live2DDialogue.alpha(1.0, 3.5));
        float midFadeOut = Live2DDialogue.alpha(3.35, 3.5);
        assertTrue(midFadeOut > 0.0f && midFadeOut < 1.0f);
        assertEquals(0.0f, Live2DDialogue.alpha(3.5, 3.5));

        var state = new Live2DDialogue.State();
        long start = 1_000_000_000L;
        state.trigger(List.of("Hi"), DialoguePlaybackMode.SEQUENTIAL, 2.0, start, new Random(1L));
        assertEquals("Hi", state.activeText(start + 500_000_000L));
        assertEquals(1.0f, state.activeAlpha(start + 500_000_000L));
        assertNull(state.activeText(start + 2_000_000_000L));
        assertEquals(0.0f, state.activeAlpha(start + 2_000_000_000L));
    }

    @Test void dialoguePlacementClampsToScreenBounds() {
        var centered = Live2DDialogue.placeBubble(200, 100, 120, 160, 100, 30, 640, 360);
        assertEquals(210, centered.x());
        assertEquals(100 - 30 - Live2DDialogue.ANCHOR_GAP, centered.y());
        assertEquals(260, centered.tailX());
        assertEquals(Live2DDialogue.TailPosition.BOTTOM, centered.tail());
        assertTrue(centered.showTail());

        var leftEdge = Live2DDialogue.placeBubble(0, 120, 40, 160, 120, 30, 640, 360);
        assertEquals(Live2DDialogue.SCREEN_MARGIN, leftEdge.x());
        assertEquals(Live2DDialogue.TailPosition.BOTTOM, leftEdge.tail());

        var rightEdge = Live2DDialogue.placeBubble(600, 120, 40, 160, 120, 30, 640, 360);
        assertEquals(640 - 120 - Live2DDialogue.SCREEN_MARGIN, rightEdge.x());
        assertEquals(Live2DDialogue.TailPosition.BOTTOM, rightEdge.tail());

        // Insufficient space above -> falls back below the model with upward tail.
        var topFallbackBelow = Live2DDialogue.placeBubble(200, 5, 100, 120, 120, 30, 640, 360);
        assertEquals(5 + 120 + Live2DDialogue.ANCHOR_GAP, topFallbackBelow.y());
        assertEquals(Live2DDialogue.TailPosition.TOP, topFallbackBelow.tail());
        assertFalse(topFallbackBelow.showTail());

        // Insufficient space above AND below -> falls back to the wider horizontal side.
        var sideFallback = Live2DDialogue.placeBubble(20, 5, 100, 200, 120, 60, 640, 220);
        assertEquals(20 + 100 + Live2DDialogue.ANCHOR_GAP, sideFallback.x());
        assertEquals(Live2DDialogue.TailPosition.NONE, sideFallback.tail());

        // Insufficient space anywhere -> clamps inside viewport without tail.
        var clamped = Live2DDialogue.placeBubble(0, 0, 200, 200, 180, 120, 220, 200);
        assertTrue(clamped.x() >= Live2DDialogue.SCREEN_MARGIN);
        assertTrue(clamped.y() >= Live2DDialogue.SCREEN_MARGIN);
        assertEquals(Live2DDialogue.TailPosition.NONE, clamped.tail());

        var bottomEdge = Live2DDialogue.placeBubble(200, 400, 100, 160, 120, 30, 640, 360);
        assertEquals(360 - 30 - Live2DDialogue.SCREEN_MARGIN, bottomEdge.y());
    }

    @Test void dialogueMaxLinesAndPlaceholderThrottleCache() {
        assertEquals(1, Live2DDialogue.maxBubbleLines(20, 9));
        assertEquals(1, Live2DDialogue.maxBubbleLines(31, 9));
        int guiScale4Lines = Live2DDialogue.maxBubbleLines(180, 9);
        assertTrue(guiScale4Lines >= 10 && guiScale4Lines <= 16, "lines=" + guiScale4Lines);

        var state = new Live2DDialogue.State();
        long start = 10_000_000_000L;
        int[] calls = {0};
        state.trigger(List.of("Hello %player%"), DialoguePlaybackMode.SEQUENTIAL, 5.0, start, new Random(1L));

        assertEquals("Hello #1", state.resolveActiveText(start, s -> "Hello #" + (++calls[0])));
        assertEquals(1, calls[0]);
        // Within throttle window -> cached result reused.
        assertEquals("Hello #1", state.resolveActiveText(start + 50_000_000L, s -> "Hello #" + (++calls[0])));
        assertEquals(1, calls[0]);
        // Past throttle window -> refreshed.
        assertEquals("Hello #2", state.resolveActiveText(
            start + Live2DDialogue.PLACEHOLDER_REFRESH_INTERVAL_NANOS, s -> "Hello #" + (++calls[0])));
        assertEquals(2, calls[0]);
        // New trigger invalidates cache immediately.
        state.trigger(List.of("Next %player%"), DialoguePlaybackMode.SEQUENTIAL, 5.0,
            start + Live2DDialogue.PLACEHOLDER_REFRESH_INTERVAL_NANOS + 1_000L, new Random(1L));
        assertEquals("Hello #3", state.resolveActiveText(
            start + Live2DDialogue.PLACEHOLDER_REFRESH_INTERVAL_NANOS + 1_000L, s -> "Hello #" + (++calls[0])));
        assertEquals(3, calls[0]);
    }

    @Test void fitBoundsTightensFrameAndPreservesCenter() {
        var narrow = Live2DModelMetrics.fitBounds(100, 50, 92, 118, 0.6263f);
        assertEquals(74, narrow.width());
        assertEquals(118, narrow.height());
        assertEquals(109, narrow.x());
        assertEquals(50, narrow.y());

        var shorter = Live2DModelMetrics.fitBounds(20, 10, 100, 240, 1.0f);
        assertEquals(100, shorter.width());
        assertEquals(100, shorter.height());
        assertEquals(20, shorter.x());
        assertEquals(80, shorter.y());

        var alreadyTight = Live2DModelMetrics.fitBounds(109, 50, 74, 118, 0.6263f);
        assertEquals(new Live2DModelMetrics.FittedBounds(109, 50, 74, 118), alreadyTight);

        assertEquals(new Live2DModelMetrics.FittedBounds(10, 20, 92, 118),
            Live2DModelMetrics.fitBounds(10, 20, 92, 118, 0.0f));
        assertEquals(new Live2DModelMetrics.FittedBounds(10, 20, 92, 118),
            Live2DModelMetrics.fitBounds(10, 20, 92, 118, Float.NaN));

        Live2DModelMetrics.record("builtin:aurelith", 1.0f, 0.6263f);
        var cached = Live2DModelMetrics.cached("builtin:aurelith");
        assertNotNull(cached);
        assertEquals(1.0f, cached.active(false), 1e-4f);
        assertEquals(0.6263f, cached.active(true), 1e-4f);
    }

    @Test void modelMetadataReadsBuiltinAndSyntheticModels() throws IOException {
        assertEquals("0 B", ModelMetadata.formatBytes(0));
        assertEquals("512 B", ModelMetadata.formatBytes(512));
        assertEquals("1.5 KB", ModelMetadata.formatBytes(1536));
        assertEquals("2.0 MB", ModelMetadata.formatBytes(2L * 1024L * 1024L));

        Path builtinDir = ModelSource.extractBuiltinModel(temporary.resolve("builtin-meta"));
        ModelMetadata builtinMeta = ModelMetadata.read(
            builtinDir.resolve(ModelSource.DEFAULT_FILE), ModelSource.DEFAULT_ID, true);
        assertTrue(builtinMeta.builtin());
        assertEquals(1, builtinMeta.textureCount());
        assertEquals(4096, builtinMeta.maxTextureWidth());
        assertEquals(4096, builtinMeta.maxTextureHeight());
        assertEquals(0, builtinMeta.motionCount());
        assertEquals(0, builtinMeta.expressionCount());
        assertTrue(builtinMeta.hasPhysics());
        assertTrue(builtinMeta.cubismVersion().startsWith("Cubism "), "version=" + builtinMeta.cubismVersion());
        assertTrue(builtinMeta.totalBytes() > 100_000L);

        // Synthetic model with Windows backslash paths, minimal MOC3 v5 header, PNG header, and JPEG header.
        Path synth = Files.createDirectory(temporary.resolve("synth")).toRealPath();
        Path texDir = Files.createDirectory(synth.resolve("tex"));
        byte[] mocHeader = new byte[]{'M', 'O', 'C', '3', 5, 0, 0, 0};
        Files.write(synth.resolve("test.moc3"), mocHeader);
        byte[] pngHeader = new byte[]{
            (byte) 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A,
            0, 0, 0, 13, 'I', 'H', 'D', 'R',
            0, 0, 0x08, 0x00, // width = 2048
            0, 0, 0x04, 0x00  // height = 1024
        };
        Files.write(texDir.resolve("a.png"), pngHeader);
        byte[] jpegHeader = new byte[]{
            (byte) 0xFF, (byte) 0xD8,
            (byte) 0xFF, (byte) 0xC0, 0x00, 0x0B, 0x08,
            0x02, 0x00, // height = 512
            0x06, 0x00, // width = 1536
            0x03, 0x01, 0x11, 0x00
        };
        Files.write(texDir.resolve("b.jpg"), jpegHeader);
        Path modelJson = synth.resolve("test.model3.json");
        Files.writeString(modelJson, """
            {
              "Version": 3,
              "Name": "SynthModel",
              "FileReferences": {
                "Moc": "test.moc3",
                "Textures": ["tex\\\\a.png", "tex\\\\b.jpg"]
              },
              "Groups": [
                {"Target": "Parameter", "Name": "EyeBlink", "Ids": ["ParamEyeLOpen"]},
                {"Target": "Parameter", "Name": "LipSync", "Ids": ["ParamMouthOpenY"]}
              ],
              "HitAreas": [{"Name": "Head", "Id": "HitHead"}]
            }
            """);

        ModelMetadata synthMeta = ModelMetadata.read(modelJson, "synth/test.model3.json", false);
        assertEquals("SynthModel", synthMeta.displayName());
        assertEquals("Cubism 5.0", synthMeta.cubismVersion());
        assertEquals(2, synthMeta.textureCount());
        assertEquals(2048, synthMeta.maxTextureWidth());
        assertEquals(1024, synthMeta.maxTextureHeight());
        assertEquals(1, synthMeta.hitAreaCount());
        assertTrue(synthMeta.hasEyeBlink());
        assertTrue(synthMeta.hasLipSync());
        assertFalse(synthMeta.hasPhysics());
        assertFalse(synthMeta.hasPose());

        // BMP header (26 bytes, negative top-down height).
        byte[] bmpHeader = new byte[26];
        bmpHeader[0] = 'B';
        bmpHeader[1] = 'M';
        // width = 512 (little-endian at offset 18)
        bmpHeader[18] = 0x00;
        bmpHeader[19] = 0x02;
        // height = -256 (0xFFFFFF00 little-endian at offset 22)
        bmpHeader[22] = 0x00;
        bmpHeader[23] = (byte) 0xFF;
        bmpHeader[24] = (byte) 0xFF;
        bmpHeader[25] = (byte) 0xFF;
        Path bmpFile = texDir.resolve("c.bmp");
        Files.write(bmpFile, bmpHeader);
        assertArrayEquals(new int[]{512, 256}, ModelMetadata.readImageDimensions(bmpFile));

        // TGA fallback only applies to .tga files.
        byte[] tgaHeader = new byte[18];
        tgaHeader[2] = 2; // uncompressed true-color
        tgaHeader[12] = 0x40;
        tgaHeader[13] = 0x01; // width = 320
        tgaHeader[14] = (byte) 0xF0;
        tgaHeader[15] = 0x00; // height = 240
        Path tgaFile = texDir.resolve("d.tga");
        Path binFile = texDir.resolve("d.bin");
        Files.write(tgaFile, tgaHeader);
        Files.write(binFile, tgaHeader);
        assertArrayEquals(new int[]{320, 240}, ModelMetadata.readImageDimensions(tgaFile));
        assertNull(ModelMetadata.readImageDimensions(binFile));

        // JPEG stops scanning at SOS (0xFF 0xDA) instead of parsing entropy data.
        byte[] jpegSosBeforeSof = new byte[]{
            (byte) 0xFF, (byte) 0xD8,
            (byte) 0xFF, (byte) 0xDA, 0x00, 0x02,
            (byte) 0xFF, (byte) 0xC0, 0x00, 0x0B, 0x08,
            0x01, 0x00, 0x02, 0x00, 0x03, 0x01, 0x11, 0x00
        };
        Path sosJpeg = texDir.resolve("sos.jpg");
        Files.write(sosJpeg, jpegSosBeforeSof);
        assertNull(ModelMetadata.readImageDimensions(sosJpeg));
    }

    @Test void previewCameraZoomsAroundCursorPansAndResets() {
        var cam = new PreviewCamera();
        assertEquals(1.0, cam.zoom(), 1e-6);
        assertEquals(100, cam.zoomPercent());

        var initial = cam.computeDrawRect(100, 50, 200, 160);
        assertEquals(new PreviewCamera.DrawRect(100, 50, 200, 160), initial);

        // Zoom in anchored to right side of viewport keeps cursor point fixed.
        double cursorX = 250.0;
        double cursorY = 130.0;
        double beforeRelX = (cursorX - (100 + 100.0) - cam.panX()) / cam.zoom();
        cam.zoomAt(3.0, cursorX, cursorY, 100, 50, 200, 160);
        assertTrue(cam.zoom() > 1.5);
        double afterRelX = (cursorX - (100 + 100.0) - cam.panX()) / cam.zoom();
        assertEquals(beforeRelX, afterRelX, 1e-6);

        // Extreme zoom clamps to [MIN_ZOOM, MAX_ZOOM].
        cam.zoomAt(100.0, cursorX, cursorY, 100, 50, 200, 160);
        assertEquals(PreviewCamera.MAX_ZOOM, cam.zoom(), 1e-6);
        cam.zoomAt(-200.0, cursorX, cursorY, 100, 50, 200, 160);
        assertEquals(PreviewCamera.MIN_ZOOM, cam.zoom(), 1e-6);

        // Pan clamps to viewport bounds and reset restores identity.
        cam.panBy(10_000.0, -10_000.0, 200, 160);
        assertTrue(cam.panX() > 0.0 && cam.panX() < 200.0);
        assertTrue(cam.panY() < 0.0 && cam.panY() > -200.0);

        cam.reset();
        assertEquals(1.0, cam.zoom(), 1e-6);
        assertEquals(0.0, cam.panX(), 1e-6);
        assertEquals(0.0, cam.panY(), 1e-6);
    }

    @Test void clickActionSerializesParsesAndMigratesLegacy() {
        assertEquals("none", Live2DClickAction.NONE.serialize());
        assertEquals("default", Live2DClickAction.DEFAULT.serialize());
        assertEquals("squash_blink", Live2DClickAction.SQUASH_BLINK.serialize());
        assertEquals("dialogue", Live2DClickAction.DIALOGUE.serialize());
        assertEquals("motion", Live2DClickAction.RANDOM_MOTION.serialize());
        assertEquals("expression", Live2DClickAction.RANDOM_EXPRESSION.serialize());

        var groupEmpty = Live2DClickAction.motionGroup("");
        assertEquals("motion_group:", groupEmpty.serialize());
        assertEquals(groupEmpty, Live2DClickAction.fromId(groupEmpty.serialize(), Live2DClickAction.NONE));

        var itemEmpty = Live2DClickAction.motionItem("", 2);
        assertEquals("motion_item:2:", itemEmpty.serialize());
        assertEquals(itemEmpty, Live2DClickAction.fromId(itemEmpty.serialize(), Live2DClickAction.NONE));

        var complexGroup = Live2DClickAction.motionGroup("组:A B");
        assertEquals("motion_group:组:A B", complexGroup.serialize());
        assertEquals(complexGroup, Live2DClickAction.fromId(complexGroup.serialize(), Live2DClickAction.NONE));

        var complexItem = Live2DClickAction.motionItem("Tap:Head 2", 3);
        assertEquals("motion_item:3:Tap:Head 2", complexItem.serialize());
        assertEquals(complexItem, Live2DClickAction.fromId(complexItem.serialize(), Live2DClickAction.NONE));

        var complexExpr = Live2DClickAction.expression("表情:开心 Smile");
        assertEquals("expression:表情:开心 Smile", complexExpr.serialize());
        assertEquals(complexExpr, Live2DClickAction.fromId(complexExpr.serialize(), Live2DClickAction.NONE));

        // Uppercase/trimmed keyword fallback
        assertEquals(Live2DClickAction.SQUASH_BLINK, Live2DClickAction.fromId("  SQUASH_BLINK ", Live2DClickAction.NONE));
        assertEquals(Live2DClickAction.RANDOM_MOTION, Live2DClickAction.fromId("motion", Live2DClickAction.NONE));
        assertEquals(Live2DClickAction.RANDOM_EXPRESSION, Live2DClickAction.fromId("expression", Live2DClickAction.NONE));

        // Malformed inputs return fallback
        assertEquals(Live2DClickAction.NONE, Live2DClickAction.fromId("bogus", Live2DClickAction.NONE));
        assertEquals(Live2DClickAction.NONE, Live2DClickAction.fromId("motion_item:-1:Tap", Live2DClickAction.NONE));
        assertEquals(Live2DClickAction.NONE, Live2DClickAction.fromId("motion_item:abc:Tap", Live2DClickAction.NONE));
        assertEquals(Live2DClickAction.NONE, Live2DClickAction.fromId("motion_item:1", Live2DClickAction.NONE));

        // Legacy migration
        assertEquals(Live2DClickAction.DEFAULT, Live2DClickAction.resolveLeft(null, true));
        assertEquals(Live2DClickAction.NONE, Live2DClickAction.resolveLeft(null, false));
        assertEquals(Live2DClickAction.DIALOGUE, Live2DClickAction.resolveLeft("dialogue", true));
        assertEquals(Live2DClickAction.DIALOGUE, Live2DClickAction.resolveRight(null));
        assertEquals(Live2DClickAction.SQUASH_BLINK, Live2DClickAction.resolveRight("squash_blink"));
        assertTrue(Live2DClickAction.DEFAULT.usesNativeTapFallback());
        assertFalse(Live2DClickAction.SQUASH_BLINK.usesNativeTapFallback());
    }

    @Test void modelActionCatalogReadsBuiltinAndSyntheticModels() throws IOException {
        ModelActionCatalog builtin = ModelActionCatalog.load(temporary, ModelSource.DEFAULT_ID);
        assertFalse(builtin.hasMotions());
        assertFalse(builtin.hasExpressions());

        Path modelJson = temporary.resolve("catalog.model3.json");
        Files.writeString(modelJson, """
            {
              "Version": 3,
              "FileReferences": {
                "Motions": {
                  "TapBody": [
                    { "File": "motions/wave.motion3.json" },
                    { "File": "" },
                    { "Name": "跳起来", "File": "motions\\\\jump.json" }
                  ],
                  "": [
                    { "File": "default_idle.motion3.json" }
                  ],
                  "Empty": [
                    { "File": "   " }
                  ]
                },
                "Expressions": [
                  { "Name": "Happy", "File": "exp/happy.exp3.json" },
                  { "Name": "Happy", "File": "exp/happy_dup.exp3.json" },
                  { "Name": "Shy", "File": "exp/shy.exp3.json" },
                  { "Name": " ", "File": "exp/blank.exp3.json" }
                ]
              }
            }
            """);

        ModelActionCatalog catalog = ModelActionCatalog.read(modelJson);
        assertTrue(catalog.hasMotions());
        assertTrue(catalog.hasExpressions());
        assertEquals(2, catalog.motionGroups().size());

        var tapBody = catalog.motionGroups().get(0);
        assertEquals("TapBody", tapBody.name());
        assertEquals(2, tapBody.items().size());
        assertEquals(0, tapBody.items().get(0).index());
        assertEquals("wave", tapBody.items().get(0).label());
        assertEquals(2, tapBody.items().get(1).index());
        assertEquals("跳起来", tapBody.items().get(1).label());
        assertEquals("wave", catalog.motionLabel("TapBody", 0));
        assertNull(catalog.motionLabel("TapBody", 1));
        assertEquals("跳起来", catalog.motionLabel("TapBody", 2));

        var unnamed = catalog.motionGroups().get(1);
        assertEquals("", unnamed.name());
        assertEquals(1, unnamed.items().size());
        assertEquals("default_idle", unnamed.items().get(0).label());

        assertEquals(List.of("Happy", "Shy"), catalog.expressions());
    }

    @Test void jsonReadersStripUtf8Bom() throws IOException {
        Path bomDir = Files.createDirectory(temporary.resolve("bom-model")).toRealPath();
        Path modelJson = bomDir.resolve("bom.model3.json");
        String body = """
            {
              "Version": 3,
              "Name": "BomDragon",
              "FileReferences": {
                "Moc": "bom.moc3",
                "Textures": [],
                "Motions": {
                  "Tap": [ { "File": "motions/wave.motion3.json" } ]
                },
                "Expressions": [
                  { "Name": "Smile", "File": "exp/smile.exp3.json" }
                ]
              }
            }
            """;
        byte[] utf8 = body.getBytes(java.nio.charset.StandardCharsets.UTF_8);
        byte[] withBom = new byte[utf8.length + 3];
        withBom[0] = (byte) 0xEF;
        withBom[1] = (byte) 0xBB;
        withBom[2] = (byte) 0xBF;
        System.arraycopy(utf8, 0, withBom, 3, utf8.length);
        Files.write(modelJson, withBom);

        ModelActionCatalog catalog = ModelActionCatalog.read(modelJson);
        assertTrue(catalog.hasMotions());
        assertEquals("wave", catalog.motionLabel("Tap", 0));
        assertEquals(List.of("Smile"), catalog.expressions());

        assertEquals("BomDragon", ModelDisplayName.read(modelJson));

        ModelMetadata meta = ModelMetadata.read(modelJson, "bom-model/bom.model3.json", false);
        assertEquals("BomDragon", meta.displayName());
        assertEquals(1, meta.motionGroupCount());
        assertEquals(1, meta.motionCount());
        assertEquals(1, meta.expressionCount());
    }
}
