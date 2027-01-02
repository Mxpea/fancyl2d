package com.aurelith.fancyl2d.client;

import java.util.Objects;
import de.keksuccino.fancymenu.customization.element.AbstractElement;
import de.keksuccino.fancymenu.customization.element.ElementBuilder;
import de.keksuccino.fancymenu.customization.element.SerializedElement;
import de.keksuccino.fancymenu.customization.layout.editor.LayoutEditorScreen;
import net.minecraft.network.chat.Component;

final class Live2DElementBuilder extends ElementBuilder<Live2DElement, Live2DEditorElement> {
    Live2DElementBuilder() { super("fancyl2d_model"); }

    @Override public Live2DElement buildDefaultInstance() { return new Live2DElement(this); }

    @Override public Live2DElement deserializeElement(SerializedElement input) {
        var element = buildDefaultInstance();
        element.model = ModelSource.normalizeId(Objects.requireNonNullElse(input.getValue("live2d_model"), Live2DSettings.DEFAULT.model()));
        element.scale = Live2DSettings.number(input.getValue("live2d_scale"), 1, 0.1, 5);
        element.follow = Live2DSettings.number(input.getValue("live2d_follow"), 0.65, 0, 1);
        element.idle = deserializeBoolean(true, input.getValue("live2d_idle"));
        element.sway = Live2DSettings.number(input.getValue("live2d_sway"), Live2DSettings.DEFAULT.sway(), 0, 1);
        element.fps = Live2DSettings.frameRate(input.getValue("live2d_fps"), Live2DSettings.DEFAULT.fps());
        double defaultBlinkRate = element.idle ? Live2DSettings.DEFAULT.blinksPerMinute() : 0;
        element.blinksPerMinute = Live2DSettings.number(input.getValue("live2d_blink_rate"), defaultBlinkRate, 0, 60);
        boolean legacyInteractive = deserializeBoolean(Live2DSettings.DEFAULT.interactive(), input.getValue("live2d_interactive"));
        element.leftClickAction = Live2DClickAction.resolveLeft(input.getValue("live2d_left_click_action"), legacyInteractive);
        element.rightClickAction = Live2DClickAction.resolveRight(input.getValue("live2d_right_click_action"));
        element.autoCrop = deserializeBoolean(Live2DSettings.DEFAULT.autoCrop(), input.getValue("live2d_auto_crop"));
        element.entrance = Live2DEntrance.fromId(input.getValue("live2d_entrance"));
        element.slideDurationMs = Live2DEntrance.slideDuration(input.getValue("live2d_slide_duration_ms"),
            Live2DEntrance.DEFAULT_SLIDE_MS);
        element.dialogues = Live2DDialogue.parseLines(input.getValue("live2d_dialogues"));
        element.dialogueMode = DialoguePlaybackMode.fromId(input.getValue("live2d_dialogue_mode"));
        element.dialogueDurationSec = Live2DDialogue.durationSeconds(input.getValue("live2d_dialogue_duration"),
            Live2DDialogue.DEFAULT_DURATION_SEC);
        return element;
    }

    @Override protected SerializedElement serializeElement(Live2DElement element, SerializedElement output) {
        output.putProperty("live2d_model", ModelSource.normalizeId(element.model));
        output.putProperty("live2d_scale", element.scale);
        output.putProperty("live2d_follow", element.follow);
        output.putProperty("live2d_idle", element.idle);
        output.putProperty("live2d_sway", element.sway);
        output.putProperty("live2d_fps", element.fps);
        output.putProperty("live2d_blink_rate", element.blinksPerMinute);
        output.putProperty("live2d_interactive", element.leftClickAction.kind() != Live2DClickAction.Kind.NONE);
        output.putProperty("live2d_left_click_action", element.leftClickAction.serialize());
        output.putProperty("live2d_right_click_action", element.rightClickAction.serialize());
        output.putProperty("live2d_auto_crop", element.autoCrop);
        output.putProperty("live2d_entrance", element.entrance.id);
        output.putProperty("live2d_slide_duration_ms", element.slideDurationMs);
        output.putProperty("live2d_dialogues", Live2DDialogue.joinLines(element.dialogues));
        output.putProperty("live2d_dialogue_mode", element.dialogueMode.id);
        output.putProperty("live2d_dialogue_duration", element.dialogueDurationSec);
        return output;
    }

    @Override public Live2DEditorElement wrapIntoEditorElement(Live2DElement element, LayoutEditorScreen editor) {
        return new Live2DEditorElement(element, editor);
    }

    @Override public Component getDisplayName(AbstractElement element) {
        return Component.translatable("fancyl2d.element");
    }

    @Override public Component[] getDescription(AbstractElement element) {
        return new Component[]{Component.translatable("fancyl2d.description")};
    }
}
