package com.aurelith.fancyl2d.client;

import com.aurelith.fancyl2d.FancyL2D;
import java.io.IOException;
import java.io.UncheckedIOException;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;
import java.util.Locale;
import java.util.Objects;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.function.Consumer;
import net.minecraft.client.gui.GuiGraphicsExtractor;
import net.minecraft.client.gui.components.Button;
import net.minecraft.client.gui.components.EditBox;
import net.minecraft.client.gui.components.Tooltip;
import net.minecraft.client.gui.screens.Screen;
import net.minecraft.client.input.KeyEvent;
import net.minecraft.client.input.MouseButtonEvent;
import net.minecraft.network.chat.CommonComponents;
import net.minecraft.network.chat.Component;
import net.minecraft.util.Util;
import org.lwjgl.glfw.GLFW;

final class ModelPickerScreen extends Screen {
    private static final int PAD = 8;
    private static final int GAP = 6;
    private static final int TOP_Y = 22;
    private static final int BOTTOM_PAD = 8;
    private static final int FOOTER_H = 20;
    private static final int ROW_H = 28;
    private static final int PREVIEW_HEADER_H = 20;
    private static final int META_HEADER_H = 16;
    private static final long LOAD_TIMEOUT_NANOS = 120_000_000_000L;

    // Color palette matching FancyL2D dark lavender theme.
    private static final int COL_PANEL_BG = 0xB814121E;
    private static final int COL_PREVIEW_BG = 0xCC100E18;
    private static final int COL_HEADER_BG = 0x991E1A2D;
    private static final int COL_BORDER = 0xFF3A3550;
    private static final int COL_ACCENT = 0xFFC8B8FF;
    private static final int COL_ACCENT_SOFT = 0x44C8B8FF;
    private static final int COL_ROW_HOVER = 0x26FFFFFF;
    private static final int COL_TEXT = 0xFFFFFFFF;
    private static final int COL_TEXT_SUB = 0xFFA8A3B8;
    private static final int COL_TEXT_MUTED = 0xFF7B7690;
    private static final int COL_ERROR = 0xFFFF8A8A;
    private static final int COL_BADGE_BUILTIN_BG = 0x553B7EA1;
    private static final int COL_BADGE_BUILTIN_FG = 0xFFAEE8FF;
    private static final int COL_BADGE_CURRENT_BG = 0x557654B8;
    private static final int COL_BADGE_CURRENT_FG = 0xFFE3D7FF;
    private static final int COL_MINI_BG = 0x662A253B;
    private static final int COL_MINI_HOVER = 0x993E3658;
    private static final int COL_CHECK_A = 0xFF171422;
    private static final int COL_CHECK_B = 0xFF1E1A2D;
    private static final int COL_SCROLL_TRACK = 0x44000000;
    private static final int COL_SCROLL_THUMB = 0x998B7BB8;
    private static final int COL_SCROLL_THUMB_ACTIVE = 0xFFC8B8FF;

    private static volatile ModelPickerScreen activeScreen;

    private final Screen parent;
    private final String currentModel;
    private final Consumer<String> select;
    private final ConcurrentHashMap<String, ModelMetadata> metadataCache = new ConcurrentHashMap<>();
    private final Set<String> metadataLoading = ConcurrentHashMap.newKeySet();
    private final Set<String> metadataFailed = ConcurrentHashMap.newKeySet();
    private final AtomicInteger metadataGeneration = new AtomicInteger();
    private final PreviewCamera camera = new PreviewCamera();

    private List<ModelChoice> models = List.of();
    private List<ModelChoice> filtered = List.of();
    private boolean scanFailed;
    private String query = "";
    private String selectedId;
    private double scrollOffset;

    // UI widgets.
    private EditBox search;
    private Button openFolderBtn;
    private Button refreshBtn;
    private Button confirmBtn;
    private Button cancelBtn;

    // Layout rects.
    private int leftX, leftY, leftW, leftH;
    private int rightW;
    private int listX, listY, listW, listH;
    private int metaX, metaY, metaW, metaH;
    private int previewX, previewY, previewW, previewH;
    private int previewViewX, previewViewY, previewViewW, previewViewH;

    // Interactive mini-button rects inside preview header.
    private int cropBtnX, cropBtnY, cropBtnW, cropBtnH;
    private int resetBtnX, resetBtnY, resetBtnW, resetBtnH;

    // Scrollbar state.
    private int scrollBarX, scrollBarY, scrollBarW, scrollBarH;
    private int scrollThumbY, scrollThumbH;
    private boolean draggingScrollbar;
    private double scrollDragStartY;
    private double scrollDragStartOffset;

    // Preview state.
    private NativeLive2DInstance previewInstance;
    private String previewModelId;
    private long previewStartedNanos;
    private boolean previewAutoCrop = true;
    private boolean draggingPreview;
    private double dragDistance;
    private double lastDragX;
    private double lastDragY;
    private double lastLookX = Double.NaN;
    private double lastLookY = Double.NaN;
    private PreviewCamera.DrawRect lastDrawRect;

    private record ModelChoice(String path, String name, boolean builtin, Path resolvedFile) {}

    ModelPickerScreen(Screen parent, String currentModel, Consumer<String> select) {
        super(Component.translatable("fancyl2d.choose_model"));
        this.parent = parent;
        this.currentModel = currentModel == null ? "" : ModelSource.normalizeId(currentModel);
        this.select = select;
        this.selectedId = this.currentModel;
        rescanModels();
    }

    static void closeActivePreview() {
        ModelPickerScreen current = activeScreen;
        if (current != null) {
            current.disposePreview();
        }
    }

    private void rescanModels() {
        List<ModelChoice> found = List.of();
        boolean failed = false;
        try {
            found = findModels();
        } catch (IOException | UncheckedIOException ex) {
            FancyL2D.LOGGER.warn("Could not list Live2D models", ex);
            failed = true;
        }
        var available = new ArrayList<ModelChoice>(found.size() + 1);
        available.add(new ModelChoice(
            ModelSource.DEFAULT_ID,
            Component.translatable("fancyl2d.builtin_aurelith").getString(),
            true,
            null));
        available.addAll(found);
        models = List.copyOf(available);
        scanFailed = failed;
        updateFiltered();

        if (findChoice(selectedId) == null) {
            selectedId = filtered.isEmpty() ? null : filtered.getFirst().path();
        }
    }

    private static List<ModelChoice> findModels() throws IOException {
        Path modelsDir = Live2DPaths.modelsDir();
        if (!Files.exists(modelsDir)) return List.of();
        Path root = modelsDir.toRealPath();
        try (var files = Files.walk(root)) {
            return files.filter(path -> path.getFileName().toString().toLowerCase(Locale.ROOT).endsWith(".model3.json"))
                .filter(path -> Files.isRegularFile(path, LinkOption.NOFOLLOW_LINKS))
                .map(path -> root.relativize(path).toString().replace('\\', '/'))
                .map(path -> {
                    try {
                        Path resolved = ContainedFile.resolve(root, path);
                        return new ModelChoice(path, ModelDisplayName.read(resolved), false, resolved);
                    } catch (IOException ex) {
                        return null;
                    }
                })
                .filter(Objects::nonNull)
                .sorted(Comparator.comparing(ModelChoice::name, String.CASE_INSENSITIVE_ORDER).thenComparing(ModelChoice::path))
                .toList();
        }
    }

    @Override
    protected void init() {
        activeScreen = this;
        computeLayout();

        int searchPad = 6;
        search = new EditBox(font, leftX + searchPad, leftY + searchPad,
            Math.max(40, leftW - searchPad * 2), 18, Component.translatable("fancyl2d.search_model"));
        search.setHint(Component.translatable("fancyl2d.search_model"));
        search.setMaxLength(256);
        search.setValue(query);
        search.setResponder(value -> {
            query = value;
            updateFiltered();
            clampScroll();
        });
        addRenderableWidget(search);

        int btnY = leftY + leftH - searchPad - FOOTER_H;
        int innerW = Math.max(40, leftW - searchPad * 2);
        int refreshW = Math.clamp(font.width(Component.translatable("fancyl2d.picker.refresh")) + 14, 38, 60);
        int openW = Math.max(40, innerW - refreshW - 4);
        openFolderBtn = addRenderableWidget(Button.builder(Component.translatable("fancyl2d.picker.open_folder"),
                ignored -> openModelsFolder())
            .bounds(leftX + searchPad, btnY, openW, FOOTER_H)
            .tooltip(Tooltip.create(Component.literal(Live2DPaths.modelsDir().toAbsolutePath().normalize().toString())))
            .build());
        refreshBtn = addRenderableWidget(Button.builder(Component.translatable("fancyl2d.picker.refresh"),
                ignored -> refreshAll())
            .bounds(leftX + searchPad + openW + 4, btnY, refreshW, FOOTER_H)
            .build());

        int footerY = height - BOTTOM_PAD - FOOTER_H;
        int actionW = Math.max(50, (rightW - GAP) / 2);
        confirmBtn = addRenderableWidget(Button.builder(Component.translatable("fancyl2d.picker.confirm"),
                ignored -> confirmSelection())
            .bounds(previewX, footerY, actionW, FOOTER_H)
            .build());
        cancelBtn = addRenderableWidget(Button.builder(CommonComponents.GUI_CANCEL,
                ignored -> onClose())
            .bounds(previewX + actionW + GAP, footerY, rightW - actionW - GAP, FOOTER_H)
            .build());

        clampScroll();
        scrollToSelected();
        updateButtonStates();
        if (selectedId != null) {
            ensureMetadataRequested(findChoice(selectedId));
        }
    }

    private void computeLayout() {
        int contentH = Math.max(120, height - TOP_Y - BOTTOM_PAD);
        int usableW = Math.max(200, width - PAD * 2 - GAP);
        leftW = Math.clamp((int) Math.round(usableW * 0.42), 140, Math.max(140, usableW - 140));
        rightW = Math.max(120, usableW - leftW);

        leftX = PAD;
        leftY = TOP_Y;
        leftH = contentH;

        listX = leftX + 6;
        listY = leftY + 28;
        listW = Math.max(40, leftW - 12);
        listH = Math.max(ROW_H, leftH - 28 - 6 - FOOTER_H - 6);

        metaX = leftX + leftW + GAP;
        metaY = TOP_Y;
        metaW = rightW;
        metaH = Math.clamp((int) Math.round(contentH * 0.30), 66, 108);

        previewX = metaX;
        previewY = metaY + metaH + GAP;
        previewW = rightW;
        previewH = Math.max(60, contentH - metaH - GAP - FOOTER_H - GAP);

        previewViewX = previewX + 1;
        previewViewY = previewY + PREVIEW_HEADER_H;
        previewViewW = Math.max(1, previewW - 2);
        previewViewH = Math.max(1, previewH - PREVIEW_HEADER_H - 1);
    }

    private void updateFiltered() {
        String normalized = query.strip().toLowerCase(Locale.ROOT);
        if (normalized.isEmpty()) {
            filtered = models;
        } else {
            filtered = models.stream()
                .filter(model -> model.path().toLowerCase(Locale.ROOT).contains(normalized)
                    || model.name().toLowerCase(Locale.ROOT).contains(normalized))
                .toList();
        }
    }

    private ModelChoice findChoice(String id) {
        if (id == null || id.isBlank()) return null;
        for (ModelChoice c : models) {
            if (c.path().equals(id)) return c;
        }
        return null;
    }

    private int selectedIndexInFiltered() {
        if (selectedId == null) return -1;
        for (int i = 0; i < filtered.size(); i++) {
            if (filtered.get(i).path().equals(selectedId)) return i;
        }
        return -1;
    }

    private void selectModel(ModelChoice choice) {
        if (choice == null) return;
        boolean changed = !choice.path().equals(selectedId);
        selectedId = choice.path();
        updateButtonStates();
        ensureMetadataRequested(choice);
        if (changed) {
            camera.reset();
            lastLookX = lastLookY = Double.NaN;
            disposePreview();
        }
    }

    private void confirmSelection() {
        ModelChoice chosen = findChoice(selectedId);
        if (chosen == null) return;
        disposePreview();
        select.accept(chosen.path());
        onClose();
    }

    private void refreshAll() {
        metadataGeneration.incrementAndGet();
        metadataCache.clear();
        metadataLoading.clear();
        metadataFailed.clear();
        String previousSelected = selectedId;
        rescanModels();
        clampScroll();
        updateButtonStates();
        disposePreview();
        if (selectedId != null) {
            ensureMetadataRequested(findChoice(selectedId));
            if (!Objects.equals(previousSelected, selectedId)) {
                camera.reset();
            }
        }
    }

    private void openModelsFolder() {
        try {
            Path dir = Files.createDirectories(Live2DPaths.modelsDir());
            Util.getPlatform().openPath(dir);
        } catch (IOException | RuntimeException ex) {
            FancyL2D.LOGGER.warn("Could not open Live2D models folder", ex);
        }
    }

    private void updateButtonStates() {
        if (confirmBtn != null) {
            confirmBtn.active = findChoice(selectedId) != null;
        }
    }

    private void ensureMetadataRequested(ModelChoice choice) {
        if (choice == null) return;
        String id = choice.path();
        if (metadataCache.containsKey(id) || metadataFailed.contains(id) || !metadataLoading.add(id)) return;
        int gen = metadataGeneration.get();
        Thread.ofVirtual().name("FancyL2D Metadata reader").start(() -> {
            try {
                Path jsonPath = choice.builtin()
                    ? ModelSource.extractBuiltinModel(Live2DPaths.builtinModelDir())
                        .resolve(ModelSource.DEFAULT_FILE)
                    : choice.resolvedFile();
                if (metadataGeneration.get() != gen) return;
                if (jsonPath != null) {
                    ModelMetadata meta = ModelMetadata.read(jsonPath, id, choice.builtin());
                    if (metadataGeneration.get() == gen) {
                        metadataCache.put(id, meta);
                    }
                } else if (metadataGeneration.get() == gen) {
                    metadataFailed.add(id);
                }
            } catch (IOException | RuntimeException ex) {
                if (metadataGeneration.get() == gen) {
                    metadataFailed.add(id);
                }
                FancyL2D.LOGGER.warn("Could not read metadata for Live2D model {}", id, ex);
            } finally {
                if (metadataGeneration.get() == gen) {
                    metadataLoading.remove(id);
                }
            }
        });
    }

    private Live2DSettings previewSettings(String modelId) {
        return new Live2DSettings(modelId, 1.0, 0.65, true, 0.0, 60, 15.0, true, previewAutoCrop);
    }

    private void ensurePreviewInstance(String modelId) {
        if (Objects.equals(previewModelId, modelId)) {
            return;
        }
        disposePreview();
        previewModelId = modelId;
        previewStartedNanos = System.nanoTime();
        try {
            var source = ModelSource.resolve(Live2DPaths.modelsDir(), modelId);
            previewInstance = new NativeLive2DInstance(source, previewSettings(modelId));
        } catch (IOException | RuntimeException | LinkageError ex) {
            FancyL2D.LOGGER.warn("Could not start preview for Live2D model {}", modelId, ex);
            previewInstance = null;
        }
    }

    private void disposePreview() {
        draggingPreview = false;
        lastDrawRect = null;
        lastLookX = lastLookY = Double.NaN;
        NativeLive2DInstance old = previewInstance;
        previewInstance = null;
        previewModelId = null;
        if (old != null) {
            old.close();
        }
    }

    private double maxScroll() {
        return Math.max(0.0, filtered.size() * (double) ROW_H - listH);
    }

    private void clampScroll() {
        scrollOffset = Math.clamp(scrollOffset, 0.0, maxScroll());
    }

    private void scrollToSelected() {
        int idx = selectedIndexInFiltered();
        if (idx < 0) return;
        double top = idx * (double) ROW_H;
        double bottom = top + ROW_H;
        if (top < scrollOffset) {
            scrollOffset = top;
        } else if (bottom > scrollOffset + listH) {
            scrollOffset = bottom - listH;
        }
        clampScroll();
    }

    private boolean isInside(double mx, double my, int x, int y, int w, int h) {
        return mx >= x && mx < x + w && my >= y && my < y + h;
    }

    @Override
    public void extractBackground(GuiGraphicsExtractor graphics, int mouseX, int mouseY, float delta) {
        super.extractBackground(graphics, mouseX, mouseY, delta);
        drawPanel(graphics, leftX, leftY, leftW, leftH, COL_PANEL_BG);
        drawPanel(graphics, metaX, metaY, metaW, metaH, COL_PANEL_BG);
        drawPanel(graphics, previewX, previewY, previewW, previewH, COL_PREVIEW_BG);
    }

    @Override
    public void extractRenderState(GuiGraphicsExtractor graphics, int mouseX, int mouseY, float delta) {
        super.extractRenderState(graphics, mouseX, mouseY, delta);
        graphics.centeredText(font, title, width / 2, 8, COL_TEXT);

        renderLeftPanel(graphics, mouseX, mouseY);
        renderMetadataPanel(graphics);
        renderPreviewPanel(graphics, mouseX, mouseY);
    }

    private void renderLeftPanel(GuiGraphicsExtractor graphics, int mouseX, int mouseY) {
        double maxS = maxScroll();
        boolean hasScrollbar = maxS > 0.5;
        int rowAreaW = hasScrollbar ? Math.max(20, listW - 6) : listW;

        graphics.enableScissor(listX, listY, listX + listW, listY + listH);
        try {
            if (filtered.isEmpty()) {
                graphics.centeredText(font, Component.translatable("fancyl2d.no_matches"),
                    listX + listW / 2, listY + Math.min(20, Math.max(4, (listH - 9) / 2)), COL_TEXT_SUB);
            } else {
                int first = Math.max(0, (int) Math.floor(scrollOffset / ROW_H));
                int last = Math.min(filtered.size() - 1, (int) Math.ceil((scrollOffset + listH) / ROW_H));
                for (int i = first; i <= last; i++) {
                    ModelChoice choice = filtered.get(i);
                    int ry = (int) Math.round(listY + i * (double) ROW_H - scrollOffset);
                    boolean isSelected = choice.path().equals(selectedId);
                    boolean isCurrent = choice.path().equals(currentModel);
                    boolean isHovered = isInside(mouseX, mouseY, listX, listY, rowAreaW, listH)
                        && mouseY >= ry && mouseY < ry + ROW_H;

                    if (isSelected) {
                        graphics.fill(listX, ry, listX + rowAreaW, ry + ROW_H - 1, COL_ACCENT_SOFT);
                        graphics.fill(listX, ry, listX + 2, ry + ROW_H - 1, COL_ACCENT);
                    } else if (isHovered) {
                        graphics.fill(listX, ry, listX + rowAreaW, ry + ROW_H - 1, COL_ROW_HOVER);
                    }

                    int textRight = listX + rowAreaW - 4;
                    if (isCurrent) {
                        textRight = drawMiniBadge(graphics,
                            Component.translatable("fancyl2d.picker.current_badge").getString(),
                            textRight, ry + 3, COL_BADGE_CURRENT_BG, COL_BADGE_CURRENT_FG) - 3;
                    }
                    if (choice.builtin()) {
                        textRight = drawMiniBadge(graphics,
                            Component.translatable("fancyl2d.picker.builtin_badge").getString(),
                            textRight, ry + 3, COL_BADGE_BUILTIN_BG, COL_BADGE_BUILTIN_FG) - 3;
                    }

                    int nameMaxW = Math.max(20, textRight - (listX + 6));
                    String nameText = font.plainSubstrByWidth(choice.name(), nameMaxW);
                    graphics.text(font, nameText, listX + 6, ry + 4, isSelected ? COL_TEXT : 0xFFEAE6F7, false);

                    String pathLabel = choice.builtin() ? ModelSource.DEFAULT_ID : choice.path();
                    String pathText = font.plainSubstrByWidth(pathLabel, Math.max(20, rowAreaW - 10));
                    graphics.text(font, pathText, listX + 6, ry + 15, COL_TEXT_MUTED, false);

                    if (isHovered) {
                        graphics.setComponentTooltipForNextFrame(
                            font,
                            List.of(Component.literal(choice.name()), Component.literal(pathLabel)),
                            mouseX, mouseY);
                    }
                }
            }
        } finally {
            graphics.disableScissor();
        }

        if (hasScrollbar) {
            scrollBarW = 4;
            scrollBarX = listX + listW - scrollBarW;
            scrollBarY = listY;
            scrollBarH = listH;
            double totalH = filtered.size() * (double) ROW_H;
            scrollThumbH = Math.max(16, (int) Math.round(listH * (listH / totalH)));
            int movable = Math.max(1, listH - scrollThumbH);
            scrollThumbY = listY + (int) Math.round((scrollOffset / maxS) * movable);

            graphics.fill(scrollBarX, scrollBarY, scrollBarX + scrollBarW, scrollBarY + scrollBarH, COL_SCROLL_TRACK);
            boolean thumbActive = draggingScrollbar
                || isInside(mouseX, mouseY, scrollBarX - 1, scrollThumbY, scrollBarW + 2, scrollThumbH);
            graphics.fill(scrollBarX, scrollThumbY, scrollBarX + scrollBarW, scrollThumbY + scrollThumbH,
                thumbActive ? COL_SCROLL_THUMB_ACTIVE : COL_SCROLL_THUMB);
        } else {
            scrollBarW = 0;
        }

        if (scanFailed) {
            graphics.centeredText(font, Component.translatable("fancyl2d.scan_failed"),
                listX + listW / 2, listY + listH - 12, 0xFFFFB0B0);
        }
    }

    private void renderMetadataPanel(GuiGraphicsExtractor graphics) {
        graphics.fill(metaX + 1, metaY + 1, metaX + metaW - 1, metaY + META_HEADER_H, COL_HEADER_BG);
        graphics.fill(metaX + 1, metaY + META_HEADER_H, metaX + metaW - 1, metaY + META_HEADER_H + 1, COL_BORDER);
        graphics.text(font, Component.translatable("fancyl2d.picker.metadata"), metaX + 6, metaY + 4, COL_ACCENT, false);

        ModelChoice choice = findChoice(selectedId);
        if (choice == null) {
            graphics.centeredText(font, Component.translatable("fancyl2d.picker.no_selection"),
                metaX + metaW / 2, metaY + META_HEADER_H + (metaH - META_HEADER_H - 9) / 2, COL_TEXT_SUB);
            return;
        }

        ModelMetadata meta = metadataCache.get(choice.path());
        if (meta == null) {
            ensureMetadataRequested(choice);
        } else {
            int badgeRight = metaX + metaW - 5;
            if (!meta.cubismVersion().isEmpty()) {
                badgeRight = drawMiniBadge(graphics, meta.cubismVersion(), badgeRight, metaY + 3,
                    0x553A3256, 0xFFD9CFFF) - 3;
            }
            if (meta.builtin()) {
                drawMiniBadge(graphics, Component.translatable("fancyl2d.picker.builtin_badge").getString(),
                    badgeRight, metaY + 3, COL_BADGE_BUILTIN_BG, COL_BADGE_BUILTIN_FG);
            }
        }

        int bodyX = metaX + 6;
        int bodyY = metaY + META_HEADER_H + 4;
        int bodyW = Math.max(20, metaW - 12);
        int bodyH = Math.max(10, metaH - META_HEADER_H - 6);

        graphics.enableScissor(metaX + 1, metaY + META_HEADER_H + 1, metaX + metaW - 1, metaY + metaH - 1);
        try {
            if (meta == null) {
                graphics.text(font, font.plainSubstrByWidth(choice.name(), bodyW), bodyX, bodyY, COL_TEXT, false);
                boolean failed = metadataFailed.contains(choice.path());
                Component status = failed
                    ? Component.translatable("fancyl2d.load_error")
                    : Component.translatable("fancyl2d.picker.loading_metadata");
                graphics.text(font, status, bodyX, bodyY + 13, failed ? COL_ERROR : COL_TEXT_SUB, false);
                return;
            }

            int rowY = bodyY;
            graphics.text(font, font.plainSubstrByWidth(meta.displayName(), bodyW), bodyX, rowY, COL_TEXT, false);
            rowY += 11;

            String pathStr = meta.builtin() ? ModelSource.DEFAULT_ID : meta.modelId();
            graphics.text(font, font.plainSubstrByWidth(pathStr, bodyW), bodyX, rowY, COL_TEXT_MUTED, false);
            rowY += 12;

            int colW = Math.max(40, (bodyW - 8) / 2);
            int col2X = bodyX + colW + 8;

            if (rowY + 9 <= bodyY + bodyH) {
                String texLine = (meta.maxTextureWidth() > 0 && meta.maxTextureHeight() > 0)
                    ? Component.translatable("fancyl2d.picker.meta.textures", meta.textureCount(),
                        meta.maxTextureWidth() + "×" + meta.maxTextureHeight()).getString()
                    : Component.translatable("fancyl2d.picker.meta.textures_count", meta.textureCount()).getString();
                String sizeLine = Component.translatable("fancyl2d.picker.meta.size",
                    ModelMetadata.formatBytes(meta.totalBytes())).getString();
                graphics.text(font, font.plainSubstrByWidth(texLine, colW), bodyX, rowY, COL_TEXT_SUB, false);
                graphics.text(font, font.plainSubstrByWidth(sizeLine, colW), col2X, rowY, COL_TEXT_SUB, false);
                rowY += 11;
            }

            if (rowY + 9 <= bodyY + bodyH) {
                String motionLine = Component.translatable("fancyl2d.picker.meta.motions",
                    meta.motionGroupCount(), meta.motionCount()).getString();
                String exprLine = Component.translatable("fancyl2d.picker.meta.expressions",
                    meta.expressionCount()).getString();
                graphics.text(font, font.plainSubstrByWidth(motionLine, colW), bodyX, rowY, COL_TEXT_SUB, false);
                graphics.text(font, font.plainSubstrByWidth(exprLine, colW), col2X, rowY, COL_TEXT_SUB, false);
                rowY += 11;
            }

            if (rowY + 9 <= bodyY + bodyH) {
                String hitLine = Component.translatable("fancyl2d.picker.meta.hit_areas",
                    meta.hitAreaCount()).getString();
                graphics.text(font, font.plainSubstrByWidth(hitLine, colW), bodyX, rowY, COL_TEXT_SUB, false);
                var ratios = Live2DModelMetrics.cached(choice.path());
                if (ratios != null) {
                    String aspectLine = Component.translatable("fancyl2d.picker.meta.aspect",
                        String.format(Locale.ROOT, "%.2f", ratios.canvas()),
                        String.format(Locale.ROOT, "%.2f", ratios.cropped())).getString();
                    graphics.text(font, font.plainSubstrByWidth(aspectLine, colW), col2X, rowY, COL_TEXT_SUB, false);
                }
                rowY += 11;
            }

            if (rowY + 9 <= bodyY + bodyH) {
                String features = formatFeatures(meta);
                String featureLine = Component.translatable("fancyl2d.picker.meta.features", features).getString();
                graphics.text(font, font.plainSubstrByWidth(featureLine, bodyW), bodyX, rowY, COL_TEXT_SUB, false);
            }
        } finally {
            graphics.disableScissor();
        }
    }

    private String formatFeatures(ModelMetadata meta) {
        var list = new ArrayList<String>(4);
        if (meta.hasPhysics()) list.add(Component.translatable("fancyl2d.picker.feature.physics").getString());
        if (meta.hasPose()) list.add(Component.translatable("fancyl2d.picker.feature.pose").getString());
        if (meta.hasEyeBlink()) list.add(Component.translatable("fancyl2d.picker.feature.eyeblink").getString());
        if (meta.hasLipSync()) list.add(Component.translatable("fancyl2d.picker.feature.lipsync").getString());
        if (list.isEmpty()) return Component.translatable("fancyl2d.picker.meta.none").getString();
        return String.join(" · ", list);
    }

    private void renderPreviewPanel(GuiGraphicsExtractor graphics, int mouseX, int mouseY) {
        graphics.fill(previewX + 1, previewY + 1, previewX + previewW - 1, previewY + PREVIEW_HEADER_H, COL_HEADER_BG);
        graphics.fill(previewX + 1, previewY + PREVIEW_HEADER_H, previewX + previewW - 1, previewY + PREVIEW_HEADER_H + 1, COL_BORDER);
        graphics.text(font, Component.translatable("fancyl2d.picker.preview"), previewX + 6, previewY + 6, COL_ACCENT, false);

        // Layout right-aligned preview header mini-controls.
        String resetLabel = Component.translatable("fancyl2d.picker.reset_view").getString();
        String cropLabel = Component.translatable(previewAutoCrop ? "fancyl2d.picker.crop_on" : "fancyl2d.picker.crop_off").getString();
        String zoomLabel = camera.zoomPercent() + "%";

        resetBtnW = font.width(resetLabel) + 8;
        resetBtnH = 14;
        resetBtnX = previewX + previewW - 4 - resetBtnW;
        resetBtnY = previewY + 3;

        cropBtnW = font.width(cropLabel) + 8;
        cropBtnH = 14;
        cropBtnX = resetBtnX - 4 - cropBtnW;
        cropBtnY = previewY + 3;

        int zoomW = font.width(zoomLabel);
        int zoomX = cropBtnX - 6 - zoomW;
        if (zoomX > previewX + 60) {
            graphics.text(font, zoomLabel, zoomX, previewY + 6, COL_TEXT_SUB, false);
        }

        boolean cropHovered = isInside(mouseX, mouseY, cropBtnX, cropBtnY, cropBtnW, cropBtnH);
        boolean resetHovered = isInside(mouseX, mouseY, resetBtnX, resetBtnY, resetBtnW, resetBtnH);
        drawMiniButton(graphics, cropBtnX, cropBtnY, cropBtnW, cropBtnH, cropLabel,
            cropHovered, previewAutoCrop);
        drawMiniButton(graphics, resetBtnX, resetBtnY, resetBtnW, resetBtnH, resetLabel,
            resetHovered, false);

        // Preview viewport with subtle checkerboard backdrop.
        graphics.enableScissor(previewViewX, previewViewY,
            previewViewX + previewViewW, previewViewY + previewViewH);
        try {
            drawCheckerboard(graphics, previewViewX, previewViewY, previewViewW, previewViewH, 10);

            ModelChoice choice = findChoice(selectedId);
            if (choice == null) {
                graphics.centeredText(font, Component.translatable("fancyl2d.picker.no_selection"),
                    previewViewX + previewViewW / 2, previewViewY + (previewViewH - 9) / 2, COL_TEXT_SUB);
                return;
            }

            Live2DLoadStatus runtimeStatus = NativeRuntime.status();
            if (runtimeStatus != Live2DLoadStatus.READY) {
                disposePreview();
                String key = runtimeStatus.errorMessage != null
                    ? runtimeStatus.errorMessage
                    : "fancyl2d.picker.loading_preview";
                graphics.centeredText(font, Component.translatable(key),
                    previewViewX + previewViewW / 2, previewViewY + (previewViewH - 9) / 2, COL_TEXT_SUB);
                return;
            }

            ensurePreviewInstance(choice.path());
            if (previewInstance == null
                || previewInstance.failed()
                || (!previewInstance.ready() && System.nanoTime() - previewStartedNanos > LOAD_TIMEOUT_NANOS)) {
                graphics.centeredText(font, Component.translatable("fancyl2d.load_error"),
                    previewViewX + previewViewW / 2, previewViewY + (previewViewH - 9) / 2, 0xFFFFB0B0);
                return;
            }

            if (!previewInstance.ready()) {
                graphics.centeredText(font, Component.translatable("fancyl2d.picker.loading_preview"),
                    previewViewX + previewViewW / 2, previewViewY + (previewViewH - 9) / 2, COL_TEXT_SUB);
                return;
            }

            PreviewCamera.DrawRect rect = camera.computeDrawRect(
                previewViewX, previewViewY, previewViewW, previewViewH);
            lastDrawRect = rect;

            if (!draggingPreview && isInside(mouseX, mouseY, previewViewX, previewViewY, previewViewW, previewViewH)) {
                double lookX = Math.clamp(2.0 * (mouseX - previewViewX) / previewViewW - 1.0, -1.0, 1.0);
                double lookY = Math.clamp(1.0 - 2.0 * (mouseY - previewViewY) / previewViewH, -1.0, 1.0);
                if (lookX != lastLookX || lookY != lastLookY) {
                    previewInstance.setDragging((float) lookX, (float) lookY);
                    lastLookX = lookX;
                    lastLookY = lookY;
                }
            }

            double targetScale = Math.min(
                1536.0 / Math.max(1, Math.max(previewViewW, previewViewH)),
                Math.max(1.0, minecraft.getWindow().getGuiScale() * 1.25));
            int fboW = Math.max(64, (int) Math.round(previewViewW * targetScale));
            int fboH = Math.max(64, (int) Math.round(previewViewH * targetScale));

            previewInstance.renderAndDraw(graphics,
                rect.x(), rect.y(), rect.width(), rect.height(),
                fboW, fboH, 1.0f);
        } finally {
            graphics.disableScissor();
        }
    }

    private void drawPanel(GuiGraphicsExtractor graphics, int x, int y, int w, int h, int bg) {
        graphics.fill(x, y, x + w, y + h, bg);
        graphics.outline(x, y, w, h, COL_BORDER);
    }

    private void drawCheckerboard(GuiGraphicsExtractor graphics, int x, int y, int w, int h, int tile) {
        graphics.fill(x, y, x + w, y + h, COL_CHECK_A);
        for (int ty = y; ty < y + h; ty += tile) {
            int row = (ty - y) / tile;
            int yEnd = Math.min(y + h, ty + tile);
            for (int tx = x + ((row & 1) == 0 ? 0 : tile); tx < x + w; tx += tile * 2) {
                int xEnd = Math.min(x + w, tx + tile);
                graphics.fill(tx, ty, xEnd, yEnd, COL_CHECK_B);
            }
        }
    }

    private int drawMiniBadge(GuiGraphicsExtractor graphics, String text, int rightX, int y, int bg, int fg) {
        int tw = font.width(text);
        int bw = tw + 6;
        int x0 = rightX - bw;
        graphics.fill(x0, y, rightX, y + 10, bg);
        graphics.text(font, text, x0 + 3, y + 1, fg, false);
        return x0;
    }

    private void drawMiniButton(GuiGraphicsExtractor graphics, int x, int y, int w, int h,
                                String label, boolean hovered, boolean active) {
        int bg = hovered ? COL_MINI_HOVER : (active ? COL_ACCENT_SOFT : COL_MINI_BG);
        int border = active ? COL_ACCENT : COL_BORDER;
        graphics.fill(x, y, x + w, y + h, bg);
        graphics.outline(x, y, w, h, border);
        graphics.text(font, label, x + (w - font.width(label)) / 2, y + 3,
            active ? COL_TEXT : 0xFFD9D4EB, false);
    }

    @Override
    public boolean mouseClicked(MouseButtonEvent event, boolean doubleClick) {
        double mx = event.x();
        double my = event.y();
        if (event.button() == GLFW.GLFW_MOUSE_BUTTON_LEFT) {
            if (isInside(mx, my, cropBtnX, cropBtnY, cropBtnW, cropBtnH)) {
                previewAutoCrop = !previewAutoCrop;
                if (previewInstance != null && previewModelId != null) {
                    previewInstance.updateSettings(previewSettings(previewModelId));
                }
                return true;
            }
            if (isInside(mx, my, resetBtnX, resetBtnY, resetBtnW, resetBtnH)) {
                camera.reset();
                return true;
            }
            if (scrollBarW > 0 && isInside(mx, my, scrollBarX - 1, scrollBarY, scrollBarW + 2, scrollBarH)) {
                draggingScrollbar = true;
                scrollDragStartY = my;
                scrollDragStartOffset = scrollOffset;
                search.setFocused(false);
                if (my < scrollThumbY || my > scrollThumbY + scrollThumbH) {
                    double frac = (my - scrollBarY - scrollThumbH * 0.5) / Math.max(1.0, scrollBarH - scrollThumbH);
                    scrollOffset = frac * maxScroll();
                    clampScroll();
                    scrollDragStartOffset = scrollOffset;
                }
                return true;
            }
            int rowAreaW = scrollBarW > 0 ? Math.max(20, listW - 6) : listW;
            if (isInside(mx, my, listX, listY, rowAreaW, listH)) {
                search.setFocused(false);
                int idx = (int) Math.floor((my - listY + scrollOffset) / ROW_H);
                if (idx >= 0 && idx < filtered.size()) {
                    ModelChoice choice = filtered.get(idx);
                    selectModel(choice);
                    if (doubleClick) {
                        confirmSelection();
                    }
                    return true;
                }
            }
            if (isInside(mx, my, previewViewX, previewViewY, previewViewW, previewViewH)) {
                search.setFocused(false);
                if (doubleClick) {
                    camera.reset();
                    return true;
                }
                draggingPreview = true;
                lastDragX = mx;
                lastDragY = my;
                dragDistance = 0.0;
                return true;
            }
        }
        return super.mouseClicked(event, doubleClick);
    }

    @Override
    public boolean mouseDragged(MouseButtonEvent event, double dx, double dy) {
        if (event.button() == GLFW.GLFW_MOUSE_BUTTON_LEFT) {
            if (draggingScrollbar) {
                int movable = Math.max(1, scrollBarH - scrollThumbH);
                double deltaY = event.y() - scrollDragStartY;
                scrollOffset = scrollDragStartOffset + (deltaY / movable) * maxScroll();
                clampScroll();
                return true;
            }
            if (draggingPreview) {
                double stepX = event.x() - lastDragX;
                double stepY = event.y() - lastDragY;
                lastDragX = event.x();
                lastDragY = event.y();
                dragDistance += Math.hypot(stepX, stepY);
                camera.panBy(stepX, stepY, previewViewW, previewViewH);
                return true;
            }
        }
        return super.mouseDragged(event, dx, dy);
    }

    @Override
    public boolean mouseReleased(MouseButtonEvent event) {
        if (event.button() == GLFW.GLFW_MOUSE_BUTTON_LEFT) {
            if (draggingScrollbar) {
                draggingScrollbar = false;
                return true;
            }
            if (draggingPreview) {
                draggingPreview = false;
                if (dragDistance < 3.0 && previewInstance != null && previewInstance.ready() && lastDrawRect != null
                    && isInside(event.x(), event.y(), previewViewX, previewViewY, previewViewW, previewViewH)
                    && isInside(event.x(), event.y(), lastDrawRect.x(), lastDrawRect.y(),
                        lastDrawRect.width(), lastDrawRect.height())) {
                    float normX = (float) Math.clamp(
                        2.0 * (event.x() - lastDrawRect.x()) / lastDrawRect.width() - 1.0, -1.0, 1.0);
                    float normY = (float) Math.clamp(
                        1.0 - 2.0 * (event.y() - lastDrawRect.y()) / lastDrawRect.height(), -1.0, 1.0);
                    previewInstance.onTap(normX, normY);
                }
                return true;
            }
        }
        return super.mouseReleased(event);
    }

    @Override
    public boolean mouseScrolled(double mx, double my, double scrollX, double scrollY) {
        if (isInside(mx, my, listX, listY, listW, listH)) {
            scrollOffset -= scrollY * ROW_H * 1.5;
            clampScroll();
            return true;
        }
        if (isInside(mx, my, previewViewX, previewViewY, previewViewW, previewViewH)) {
            camera.zoomAt(scrollY, mx, my, previewViewX, previewViewY, previewViewW, previewViewH);
            return true;
        }
        return super.mouseScrolled(mx, my, scrollX, scrollY);
    }

    @Override
    public boolean keyPressed(KeyEvent event) {
        int key = event.key();
        if (key == GLFW.GLFW_KEY_UP || key == GLFW.GLFW_KEY_DOWN) {
            if (!filtered.isEmpty()) {
                int idx = selectedIndexInFiltered();
                int next = key == GLFW.GLFW_KEY_UP
                    ? (idx <= 0 ? 0 : idx - 1)
                    : (idx < 0 ? 0 : Math.min(filtered.size() - 1, idx + 1));
                selectModel(filtered.get(next));
                scrollToSelected();
                return true;
            }
        } else if (key == GLFW.GLFW_KEY_ENTER || key == GLFW.GLFW_KEY_KP_ENTER) {
            if (findChoice(selectedId) != null) {
                confirmSelection();
                return true;
            }
        }
        return super.keyPressed(event);
    }

    @Override
    public void removed() {
        disposePreview();
        if (activeScreen == this) {
            activeScreen = null;
        }
        super.removed();
    }

    @Override
    public void onClose() {
        disposePreview();
        minecraft.setScreen(parent);
    }
}
