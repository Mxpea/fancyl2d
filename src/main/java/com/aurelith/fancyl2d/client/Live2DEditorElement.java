package com.aurelith.fancyl2d.client;

import de.keksuccino.fancymenu.customization.element.editor.AbstractEditorElement;
import de.keksuccino.fancymenu.customization.layout.editor.LayoutEditorScreen;
import de.keksuccino.fancymenu.util.rendering.ui.UIBase;
import de.keksuccino.fancymenu.util.rendering.ui.contextmenu.v2.ContextMenu;
import de.keksuccino.fancymenu.util.rendering.ui.icon.MaterialIcons;
import de.keksuccino.fancymenu.util.rendering.ui.tooltip.UITooltip;
import java.util.Arrays;
import java.util.Objects;
import java.util.function.Consumer;
import java.util.function.Supplier;
import net.minecraft.network.chat.Component;
import net.minecraft.network.chat.Style;

final class Live2DEditorElement extends AbstractEditorElement<Live2DEditorElement, Live2DElement> {
    private static final double DEFAULT_ENABLED_SWAY = 0.5;
    private static final int[] FPS_PRESETS = {30, 60, 120, Live2DSettings.UNLIMITED_FPS};

    private double lastFollow;
    private double lastSway;
    private double lastBlinkRate;
    private String actionCatalogModelId;
    private ModelActionCatalog actionCatalog = ModelActionCatalog.EMPTY;
    private ContextMenu leftActionMenu;
    private ContextMenu rightActionMenu;

    Live2DEditorElement(Live2DElement element, LayoutEditorScreen editor) {
        super(element, editor);
        this.lastFollow = element.follow;
        this.lastSway = element.sway;
        this.lastBlinkRate = element.blinksPerMinute;
    }

    @Override
    public void init() {
        super.init();
        if (NativeRuntime.isReady() && element.model != null && !element.model.isBlank()) {
            NativeLive2DInstance.probeAspectRatiosAsync(element.model, null);
        }
        rightClickMenu.addClickableEntry("fancyl2d_choose_model", Component.translatable("fancyl2d.choose_model"),
                (menu, entry) -> openContextMenuScreen(new ModelPickerScreen(editor, element.model, path -> {
                    if (!path.equals(element.model)) {
                        var before = createSnapshot();
                        element.model = path;
                        saveSnapshot(before);
                        refreshActionSubmenusIfModelChanged();
                        NativeLive2DInstance.probeAspectRatiosAsync(path, null);
                    }
                })))
            .setIcon(MaterialIcons.FACE)
            .setTooltipSupplier((menu, entry) -> UITooltip.of(Component.literal(element.model)));

        rightClickMenu.addSeparatorEntry("fancyl2d_separator_top");

        addDisplayMenu();
        addAnimationMenu();
        addInteractionMenu();
    }

    private void addDisplayMenu() {
        var submenu = new ContextMenu();

        addDoubleInputContextMenuEntryTo(submenu, "fancyl2d_scale", Live2DEditorElement.class,
                e -> e.element.scale,
                (e, v) -> e.element.scale = Math.clamp(v, 0.1, 5.0),
                Component.translatable("fancyl2d.scale"),
                true, Live2DSettings.DEFAULT.scale(),
                raw -> isDoubleInRange(raw, 0.1, 5.0),
                raw -> rangeTooltip("0.1", "5.0"))
            .setIcon(MaterialIcons.ZOOM_IN);

        addToggleContextMenuEntryTo(submenu, "fancyl2d_auto_crop", Live2DEditorElement.class,
                e -> e.element.autoCrop,
                (e, enabled) -> {
                    e.element.autoCrop = enabled;
                    if (enabled) {
                        e.requestFitFrame(true, false);
                    }
                },
                "fancyl2d.auto_crop")
            .setIcon(MaterialIcons.CROP);

        submenu.addClickableEntry("fancyl2d_fit_aspect", Component.translatable("fancyl2d.fit_aspect"),
                (menu, entry) -> requestFitFrame(element.autoCrop, true))
            .setIcon(MaterialIcons.ASPECT_RATIO)
            .setTooltipSupplier((menu, entry) -> UITooltip.of(Component.translatable("fancyl2d.fit_aspect.hint")));

        var fpsMenu = new ContextMenu();
        for (int preset : FPS_PRESETS) {
            String entryId = preset == Live2DSettings.UNLIMITED_FPS ? "fancyl2d_fps_unlimited" : "fancyl2d_fps_" + preset;
            Component baseLabel = preset == Live2DSettings.UNLIMITED_FPS
                ? Component.translatable("fancyl2d.fps.unlimited")
                : Component.translatable("fancyl2d.fps.value", preset);
            fpsMenu.addClickableEntry(entryId, baseLabel, (menu, entry) -> {
                    if (element.fps != preset) {
                        var before = createSnapshot();
                        element.fps = preset;
                        saveSnapshot(before);
                    }
                })
                .setLabelSupplier((menu, entry) -> selectedLabel(element.fps == preset, baseLabel));
        }
        fpsMenu.addSeparatorEntry("fancyl2d_fps_separator");
        addIntegerInputContextMenuEntryTo(fpsMenu, "fancyl2d_fps_custom", Live2DEditorElement.class,
                e -> e.element.fps,
                (e, v) -> e.element.fps = v == Live2DSettings.UNLIMITED_FPS
                    ? Live2DSettings.UNLIMITED_FPS
                    : Math.clamp(v, 15, 120),
                Component.translatable("fancyl2d.fps.custom"),
                true, Live2DSettings.DEFAULT.fps(),
                Live2DEditorElement::isValidFpsInput,
                raw -> UITooltip.of(Component.translatable("fancyl2d.validation.fps")))
            .setIcon(MaterialIcons.TUNE);

        submenu.addSubMenuEntry("fancyl2d_fps", Component.translatable("fancyl2d.fps", formatFpsValue(element.fps)), fpsMenu)
            .setLabelSupplier((menu, entry) -> Component.translatable("fancyl2d.fps", formatFpsValue(element.fps)))
            .setIcon(MaterialIcons.SPEED);

        submenu.addSeparatorEntry("fancyl2d_display_separator");

        submenu.addClickableEntry("fancyl2d_live_preview", Component.translatable("fancyl2d.preview_enable"),
                (menu, entry) -> Live2DEditorPreview.toggle(editor, element))
            .setLabelSupplier((menu, entry) -> Component.translatable(
                Live2DEditorPreview.selected(editor, element) ? "fancyl2d.preview_disable" : "fancyl2d.preview_enable"))
            .setIcon(MaterialIcons.PREVIEW);

        rightClickMenu.addSubMenuEntry("fancyl2d_menu_display", Component.translatable("fancyl2d.menu.display"), submenu)
            .setIcon(MaterialIcons.DISPLAY_SETTINGS);
    }

    private void addAnimationMenu() {
        var submenu = new ContextMenu();

        addToggleContextMenuEntryTo(submenu, "fancyl2d_follow", Live2DEditorElement.class,
                e -> e.element.follow > 0,
                (e, enabled) -> {
                    if (enabled) {
                        e.element.follow = e.lastFollow > 0 ? e.lastFollow : Live2DSettings.DEFAULT.follow();
                    } else {
                        if (e.element.follow > 0) e.lastFollow = e.element.follow;
                        e.element.follow = 0.0;
                    }
                },
                "fancyl2d.follow")
            .setIcon(MaterialIcons.EYE_TRACKING);

        addToggleContextMenuEntryTo(submenu, "fancyl2d_sway", Live2DEditorElement.class,
                e -> e.element.sway > 0,
                (e, enabled) -> {
                    if (enabled) {
                        e.element.sway = e.lastSway > 0 ? e.lastSway : DEFAULT_ENABLED_SWAY;
                    } else {
                        if (e.element.sway > 0) e.lastSway = e.element.sway;
                        e.element.sway = 0.0;
                    }
                },
                "fancyl2d.sway")
            .setIcon(MaterialIcons.WAVES);

        addToggleContextMenuEntryTo(submenu, "fancyl2d_idle", Live2DEditorElement.class,
                e -> e.element.idle,
                (e, enabled) -> e.element.idle = enabled,
                "fancyl2d.idle")
            .setIcon(MaterialIcons.SELF_IMPROVEMENT);

        addToggleContextMenuEntryTo(submenu, "fancyl2d_blink", Live2DEditorElement.class,
                e -> e.element.blinksPerMinute > 0,
                (e, enabled) -> {
                    if (enabled) {
                        e.element.blinksPerMinute = e.lastBlinkRate > 0 ? e.lastBlinkRate : Live2DSettings.DEFAULT.blinksPerMinute();
                    } else {
                        if (e.element.blinksPerMinute > 0) e.lastBlinkRate = e.element.blinksPerMinute;
                        e.element.blinksPerMinute = 0.0;
                    }
                },
                "fancyl2d.blink")
            .setIcon(MaterialIcons.VISIBILITY);

        var entranceMenu = new ContextMenu();
        for (var choice : Live2DEntrance.values()) {
            Component baseLabel = Component.translatable("fancyl2d.entrance." + choice.id);
            entranceMenu.addClickableEntry("fancyl2d_entrance_" + choice.id, baseLabel, (menu, entry) -> {
                    if (element.entrance != choice) {
                        var before = createSnapshot();
                        element.entrance = choice;
                        saveSnapshot(before);
                    }
                    Live2DEditorPreview.replayEntrance(editor, element);
                })
                .setLabelSupplier((menu, entry) -> selectedLabel(element.entrance == choice, baseLabel));
        }
        entranceMenu.addSeparatorEntry("fancyl2d_entrance_separator");
        addIntegerInputContextMenuEntryTo(entranceMenu, "fancyl2d_slide_duration", Live2DEditorElement.class,
                e -> e.element.slideDurationMs,
                (e, value) -> {
                    e.element.slideDurationMs = Math.clamp(value, 150, 5000);
                    Live2DEditorPreview.replayEntrance(e.editor, e.element);
                },
                Component.translatable("fancyl2d.entrance.slide_duration"),
                true, Live2DEntrance.DEFAULT_SLIDE_MS,
                raw -> isIntInRange(raw, 150, 5000),
                raw -> rangeTooltip("150", "5000"))
            .setIcon(MaterialIcons.TIMER);

        submenu.addSubMenuEntry("fancyl2d_entrance",
                Component.translatable("fancyl2d.entrance_current",
                    themedValue(Component.translatable("fancyl2d.entrance." + element.entrance.id))),
                entranceMenu)
            .setLabelSupplier((menu, entry) -> Component.translatable("fancyl2d.entrance_current",
                themedValue(Component.translatable("fancyl2d.entrance." + element.entrance.id))))
            .setIcon(MaterialIcons.AUTO_AWESOME_MOTION);

        rightClickMenu.addSubMenuEntry("fancyl2d_menu_animation", Component.translatable("fancyl2d.menu.animation"), submenu)
            .setIcon(MaterialIcons.ANIMATION);
    }

    private void addInteractionMenu() {
        var submenu = new ContextMenu();

        leftActionMenu = new ContextMenu();
        rightActionMenu = new ContextMenu();
        refreshActionSubmenusIfModelChanged();

        submenu.addSubMenuEntry("fancyl2d_left_click_action",
                Component.translatable("fancyl2d.action.left_click", themedValue(describeAction(element.leftClickAction))),
                leftActionMenu)
            .setLabelSupplier((menu, entry) -> Component.translatable("fancyl2d.action.left_click",
                themedValue(describeAction(element.leftClickAction))))
            .setTooltipSupplier((menu, entry) -> UITooltip.of(Component.translatable("fancyl2d.action.left_click.hint")))
            .setIcon(MaterialIcons.LEFT_CLICK);

        submenu.addSubMenuEntry("fancyl2d_right_click_action",
                Component.translatable("fancyl2d.action.right_click", themedValue(describeAction(element.rightClickAction))),
                rightActionMenu)
            .setLabelSupplier((menu, entry) -> Component.translatable("fancyl2d.action.right_click",
                themedValue(describeAction(element.rightClickAction))))
            .setTooltipSupplier((menu, entry) -> UITooltip.of(Component.translatable("fancyl2d.action.right_click.hint")))
            .setIcon(MaterialIcons.RIGHT_CLICK);

        submenu.addSeparatorEntry("fancyl2d_interaction_separator");

        addStringInputContextMenuEntryTo(submenu, "fancyl2d_dialogue_edit", Live2DEditorElement.class,
                e -> Live2DDialogue.joinLines(e.element.dialogues),
                (e, value) -> e.element.dialogues = Live2DDialogue.parseLines(value),
                null, true, true,
                Component.translatable("fancyl2d.dialogue.edit"),
                true, "", null, null)
            .setIcon(MaterialIcons.EDIT_NOTE)
            .setLabelSupplier((menu, entry) -> element.dialogues.isEmpty()
                ? Component.translatable("fancyl2d.dialogue.edit")
                : Component.translatable("fancyl2d.dialogue.edit_count", element.dialogues.size()))
            .setTooltipSupplier((menu, entry) -> UITooltip.of(Component.translatable("fancyl2d.dialogue.hint")));

        addCycleContextMenuEntryTo(submenu, "fancyl2d_dialogue_mode",
                Arrays.asList(DialoguePlaybackMode.values()),
                Live2DEditorElement.class,
                e -> e.element.dialogueMode,
                (e, mode) -> e.element.dialogueMode = mode,
                (menu, entry, mode) -> Component.translatable("fancyl2d.dialogue.mode",
                    themedValue(Component.translatable("fancyl2d.dialogue.mode." + mode.id))))
            .setIcon(MaterialIcons.REPEAT);

        addDoubleInputContextMenuEntryTo(submenu, "fancyl2d_dialogue_duration", Live2DEditorElement.class,
                e -> e.element.dialogueDurationSec,
                (e, value) -> e.element.dialogueDurationSec = Math.clamp(
                    value, Live2DDialogue.MIN_DURATION_SEC, Live2DDialogue.MAX_DURATION_SEC),
                Component.translatable("fancyl2d.dialogue.duration"),
                true, Live2DDialogue.DEFAULT_DURATION_SEC,
                raw -> isDoubleInRange(raw, Live2DDialogue.MIN_DURATION_SEC, Live2DDialogue.MAX_DURATION_SEC),
                raw -> rangeTooltip("0.5", "30.0"))
            .setIcon(MaterialIcons.TIMER);

        rightClickMenu.addSubMenuEntry("fancyl2d_menu_interaction", Component.translatable("fancyl2d.menu.interaction"), submenu)
            .setTickAction((menu, entry, hovered) -> refreshActionSubmenusIfModelChanged())
            .setIcon(MaterialIcons.CHAT);
    }

    private void refreshActionSubmenusIfModelChanged() {
        if (leftActionMenu == null || rightActionMenu == null) {
            return;
        }
        String currentModel = element.model == null ? "" : element.model;
        if (Objects.equals(actionCatalogModelId, currentModel)) {
            return;
        }
        if (leftActionMenu.isOpen() || rightActionMenu.isOpen()
            || leftActionMenu.isSubMenuOpen() || rightActionMenu.isSubMenuOpen()) {
            return;
        }
        actionCatalogModelId = currentModel;
        actionCatalog = ModelActionCatalog.load(Live2DPaths.modelsDir(), currentModel);
        populateClickActionMenu(leftActionMenu, "fancyl2d_left",
            () -> element.leftClickAction,
            action -> element.leftClickAction = action);
        populateClickActionMenu(rightActionMenu, "fancyl2d_right",
            () -> element.rightClickAction,
            action -> element.rightClickAction = action);
    }

    private void populateClickActionMenu(ContextMenu menu, String prefix,
                                         Supplier<Live2DClickAction> getter,
                                         Consumer<Live2DClickAction> setter) {
        menu.clearEntries();
        addActionChoice(menu, prefix + "_none", Live2DClickAction.NONE,
            Component.translatable("fancyl2d.action.none"), null, MaterialIcons.BLOCK, getter, setter);
        addActionChoice(menu, prefix + "_default", Live2DClickAction.DEFAULT,
            Component.translatable("fancyl2d.action.default"),
            Component.translatable("fancyl2d.action.default.hint"), MaterialIcons.TOUCH_APP, getter, setter);
        addActionChoice(menu, prefix + "_squash_blink", Live2DClickAction.SQUASH_BLINK,
            Component.translatable("fancyl2d.action.squash_blink"),
            Component.translatable("fancyl2d.action.squash_blink.hint"), MaterialIcons.COMPRESS, getter, setter);
        addActionChoice(menu, prefix + "_dialogue", Live2DClickAction.DIALOGUE,
            Component.translatable("fancyl2d.action.dialogue"),
            Component.translatable("fancyl2d.action.dialogue.hint"), MaterialIcons.CHAT_BUBBLE, getter, setter);

        menu.addSeparatorEntry(prefix + "_separator");

        var motionMenu = new ContextMenu();
        if (actionCatalog.hasMotions()) {
            addActionChoice(motionMenu, prefix + "_motion_random", Live2DClickAction.RANDOM_MOTION,
                Component.translatable("fancyl2d.action.motion.random"), null, MaterialIcons.SHUFFLE, getter, setter);
            motionMenu.addSeparatorEntry(prefix + "_motion_separator");
            var groups = actionCatalog.motionGroups();
            for (int g = 0; g < groups.size(); g++) {
                var group = groups.get(g);
                Component groupLabel = formatGroupName(group.name());
                if (group.items().size() == 1) {
                    var item = group.items().getFirst();
                    Live2DClickAction action = Live2DClickAction.motionItem(group.name(), item.index());
                    addActionChoice(motionMenu, prefix + "_motion_g" + g + "_i" + item.index(), action,
                        Component.translatable("fancyl2d.action.motion.single", groupLabel, item.label()),
                        null, MaterialIcons.PLAY_ARROW, getter, setter);
                } else {
                    var groupMenu = new ContextMenu();
                    Live2DClickAction groupRandom = Live2DClickAction.motionGroup(group.name());
                    addActionChoice(groupMenu, prefix + "_motion_g" + g + "_random", groupRandom,
                        Component.translatable("fancyl2d.action.motion.group_random"),
                        null, MaterialIcons.SHUFFLE, getter, setter);
                    groupMenu.addSeparatorEntry(prefix + "_motion_g" + g + "_sep");
                    for (var item : group.items()) {
                        Live2DClickAction action = Live2DClickAction.motionItem(group.name(), item.index());
                        addActionChoice(groupMenu, prefix + "_motion_g" + g + "_i" + item.index(), action,
                            Component.literal("#" + item.index() + " " + item.label()),
                            null, MaterialIcons.PLAY_ARROW, getter, setter);
                    }
                    motionMenu.addSubMenuEntry(prefix + "_motion_g" + g,
                            Component.translatable("fancyl2d.action.motion.group", groupLabel, group.items().size()),
                            groupMenu)
                        .setIcon(MaterialIcons.PLAY_CIRCLE);
                }
            }
        } else {
            motionMenu.addClickableEntry(prefix + "_motion_empty",
                    Component.translatable("fancyl2d.action.motion.empty"), (m, e) -> {})
                .setIsActiveSupplier((m, e) -> false);
        }
        menu.addSubMenuEntry(prefix + "_motion", Component.translatable("fancyl2d.action.motion"), motionMenu)
            .setIcon(MaterialIcons.PLAY_CIRCLE);

        var expressionMenu = new ContextMenu();
        if (actionCatalog.hasExpressions()) {
            addActionChoice(expressionMenu, prefix + "_expr_random", Live2DClickAction.RANDOM_EXPRESSION,
                Component.translatable("fancyl2d.action.expression.random"), null, MaterialIcons.SHUFFLE, getter, setter);
            expressionMenu.addSeparatorEntry(prefix + "_expr_separator");
            var expressions = actionCatalog.expressions();
            for (int i = 0; i < expressions.size(); i++) {
                String exprName = expressions.get(i);
                addActionChoice(expressionMenu, prefix + "_expr_" + i, Live2DClickAction.expression(exprName),
                    Component.literal(exprName), null, MaterialIcons.MOOD, getter, setter);
            }
        } else {
            expressionMenu.addClickableEntry(prefix + "_expr_empty",
                    Component.translatable("fancyl2d.action.expression.empty"), (m, e) -> {})
                .setIsActiveSupplier((m, e) -> false);
        }
        menu.addSubMenuEntry(prefix + "_expression", Component.translatable("fancyl2d.action.expression"), expressionMenu)
            .setIcon(MaterialIcons.MOOD);
    }

    private void addActionChoice(ContextMenu menu, String entryId, Live2DClickAction choice,
                                 Component baseLabel, Component tooltip,
                                 de.keksuccino.fancymenu.util.rendering.ui.icon.MaterialIcon icon,
                                 Supplier<Live2DClickAction> getter,
                                 Consumer<Live2DClickAction> setter) {
        var entry = menu.addClickableEntry(entryId, baseLabel, (m, e) -> {
                if (!Objects.equals(getter.get(), choice)) {
                    var before = createSnapshot();
                    setter.accept(choice);
                    saveSnapshot(before);
                }
            })
            .setLabelSupplier((m, e) -> selectedLabel(Objects.equals(getter.get(), choice), baseLabel))
            .setIcon(icon);
        if (tooltip != null) {
            entry.setTooltipSupplier((m, e) -> UITooltip.of(tooltip));
        }
    }

    private Component describeAction(Live2DClickAction action) {
        if (action == null) {
            return Component.translatable("fancyl2d.action.none");
        }
        return switch (action.kind()) {
            case NONE -> Component.translatable("fancyl2d.action.none");
            case DEFAULT -> Component.translatable("fancyl2d.action.default");
            case SQUASH_BLINK -> Component.translatable("fancyl2d.action.squash_blink");
            case DIALOGUE -> Component.translatable("fancyl2d.action.dialogue");
            case MOTION -> {
                if (action.target() == null) {
                    yield Component.translatable("fancyl2d.action.motion.random");
                }
                Component groupLabel = formatGroupName(action.target());
                if (action.index() < 0) {
                    yield Component.translatable("fancyl2d.action.motion.summary_group", groupLabel);
                }
                String label = actionCatalog.motionLabel(action.target(), action.index());
                if (label != null) {
                    yield Component.translatable("fancyl2d.action.motion.single", groupLabel, label);
                }
                yield Component.translatable("fancyl2d.action.motion.summary_item", groupLabel, action.index());
            }
            case EXPRESSION -> (action.target() == null || action.target().isEmpty())
                ? Component.translatable("fancyl2d.action.expression.random")
                : Component.translatable("fancyl2d.action.expression.summary", action.target());
        };
    }

    private static Component formatGroupName(String groupName) {
        return (groupName == null || groupName.isEmpty())
            ? Component.translatable("fancyl2d.action.motion.default_group")
            : Component.literal(groupName);
    }

    private void requestFitFrame(boolean useCropped, boolean createOwnSnapshot) {
        String modelId = element.model;
        if (modelId == null || modelId.isBlank()) return;
        var cached = Live2DModelMetrics.cached(modelId);
        if (cached != null) {
            applyFitFrame(cached, useCropped, createOwnSnapshot);
            return;
        }
        NativeLive2DInstance.probeAspectRatiosAsync(modelId, ratios -> {
            if (LayoutEditorScreen.getCurrentInstance() == editor
                && editor.getElementByInstanceIdentifier(element.getInstanceIdentifier()) == this
                && modelId.equals(element.model)
                && (!useCropped || element.autoCrop)) {
                applyFitFrame(ratios, useCropped, true);
            }
        });
    }

    private void applyFitFrame(Live2DModelMetrics.AspectRatios ratios, boolean useCropped, boolean createOwnSnapshot) {
        int oldX = element.getAbsoluteX();
        int oldY = element.getAbsoluteY();
        int oldW = element.getAbsoluteWidth();
        int oldH = element.getAbsoluteHeight();
        var fitted = Live2DModelMetrics.fitBounds(oldX, oldY, oldW, oldH, ratios.active(useCropped));
        if (fitted.width() == oldW && fitted.height() == oldH) return;
        Object before = createOwnSnapshot ? createSnapshot() : null;
        setOwnWidth(fitted.width());
        setOwnHeight(fitted.height());
        rebaseAutoSizing();
        if (!element.isArrangedByContainer()) {
            moveToScreenPosition(fitted.x(), fitted.y());
        }
        if (before != null) {
            saveSnapshot(before);
        }
    }

    private static Component themedValue(Component text) {
        return text.copy().withStyle(Style.EMPTY.withColor(UIBase.getUITheme().success_color.getColorInt()));
    }

    private static Component selectedLabel(boolean active, Component label) {
        if (!active) return label;
        return Component.literal("✓ ")
            .withStyle(Style.EMPTY.withColor(UIBase.getUITheme().success_color.getColorInt()))
            .append(label.copy().withStyle(Style.EMPTY));
    }

    private static Component formatFpsValue(int fps) {
        return themedValue(fps <= Live2DSettings.UNLIMITED_FPS
            ? Component.translatable("fancyl2d.fps.unlimited")
            : Component.translatable("fancyl2d.fps.value", fps));
    }

    private static boolean isDoubleInRange(String raw, double min, double max) {
        if (raw == null || raw.isBlank()) return false;
        try {
            double value = Double.parseDouble(raw.trim());
            return Double.isFinite(value) && value >= min && value <= max;
        } catch (NumberFormatException ex) {
            return false;
        }
    }

    private static boolean isIntInRange(String raw, int min, int max) {
        if (raw == null || raw.isBlank()) return false;
        try {
            int value = Integer.parseInt(raw.trim());
            return value >= min && value <= max;
        } catch (NumberFormatException ex) {
            return false;
        }
    }

    private static boolean isValidFpsInput(String raw) {
        if (raw == null || raw.isBlank()) return false;
        try {
            int value = Integer.parseInt(raw.trim());
            return value == Live2DSettings.UNLIMITED_FPS || (value >= 15 && value <= 120);
        } catch (NumberFormatException ex) {
            return false;
        }
    }

    private static UITooltip rangeTooltip(String min, String max) {
        return UITooltip.of(Component.translatable("fancyl2d.validation.range", min, max));
    }
}
