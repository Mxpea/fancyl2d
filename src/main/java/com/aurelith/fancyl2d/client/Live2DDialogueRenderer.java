package com.aurelith.fancyl2d.client;

import com.aurelith.fancyl2d.FancyL2D;
import de.keksuccino.fancymenu.customization.placeholder.PlaceholderParser;
import java.util.List;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.Font;
import net.minecraft.client.gui.GuiGraphicsExtractor;
import net.minecraft.network.chat.Component;
import net.minecraft.util.ARGB;
import net.minecraft.util.FormattedCharSequence;

/** Minecraft GUI renderer for active preset dialogue speech bubbles. */
final class Live2DDialogueRenderer {
    static void renderBubble(GuiGraphicsExtractor graphics, Live2DDialogue.State state,
                             int modelX, int modelY, int modelWidth,
                             float elementOpacity, long nowNanos) {
        String rawText = state.activeText(nowNanos);
        if (rawText == null || rawText.isEmpty()) return;

        float effectiveAlpha = state.activeAlpha(nowNanos) * Math.clamp(elementOpacity, 0.0f, 1.0f);
        int textAlphaByte = Math.round(effectiveAlpha * 255.0f);
        if (textAlphaByte < 4) return;

        String text = resolvePlaceholders(rawText);
        if (text.isBlank()) return;

        Font font = Minecraft.getInstance().font;
        int screenWidth = graphics.guiWidth();
        int screenHeight = graphics.guiHeight();
        int maxWrap = Math.max(40, Math.min(Live2DDialogue.MAX_TEXT_WIDTH,
            screenWidth - 2 * (Live2DDialogue.SCREEN_MARGIN + Live2DDialogue.PADDING_X)));
        List<FormattedCharSequence> wrapped = font.split(Component.literal(text), maxWrap);
        if (wrapped.isEmpty()) return;

        int contentWidth = 0;
        for (FormattedCharSequence line : wrapped) {
            contentWidth = Math.max(contentWidth, font.width(line));
        }
        int bubbleWidth = contentWidth + Live2DDialogue.PADDING_X * 2;
        int bubbleHeight = wrapped.size() * font.lineHeight
            + Math.max(0, wrapped.size() - 1) * Live2DDialogue.LINE_GAP
            + Live2DDialogue.PADDING_Y * 2;

        Live2DDialogue.Placement p = Live2DDialogue.placeBubble(
            modelX, modelY, modelWidth, bubbleWidth, bubbleHeight, screenWidth, screenHeight);
        int bgColor = ARGB.color(Math.round(effectiveAlpha * 216.0f), 0x16, 0x14, 0x20);
        int borderColor = ARGB.color(Math.round(effectiveAlpha * 204.0f), 0xC8, 0xB8, 0xFF);
        int textColor = ARGB.color(textAlphaByte, 0xFF, 0xFF, 0xFF);

        graphics.nextStratum();

        int x0 = p.x();
        int y0 = p.y();
        int x1 = x0 + bubbleWidth;
        int y1 = y0 + bubbleHeight;

        // Chamfered translucent bubble fill.
        graphics.fill(x0 + 1, y0, x1 - 1, y1, bgColor);
        graphics.fill(x0, y0 + 1, x0 + 1, y1 - 1, bgColor);
        graphics.fill(x1 - 1, y0 + 1, x1, y1 - 1, bgColor);

        // Crisp lavender border.
        graphics.fill(x0 + 1, y0, x1 - 1, y0 + 1, borderColor);
        graphics.fill(x0 + 1, y1 - 1, x1 - 1, y1, borderColor);
        graphics.fill(x0, y0 + 1, x0 + 1, y1 - 1, borderColor);
        graphics.fill(x1 - 1, y0 + 1, x1, y1 - 1, borderColor);

        // Downward pointer tail when bubble sits above the model.
        if (p.showTail()) {
            int tx = p.tailX();
            graphics.fill(tx - 2, y1 - 1, tx + 3, y1, bgColor);
            graphics.fill(tx - 1, y1, tx + 2, y1 + 1, bgColor);
            graphics.fill(tx, y1 + 1, tx + 1, y1 + 2, bgColor);

            graphics.fill(tx - 2, y1, tx - 1, y1 + 1, borderColor);
            graphics.fill(tx + 2, y1, tx + 3, y1 + 1, borderColor);
            graphics.fill(tx - 1, y1 + 1, tx, y1 + 2, borderColor);
            graphics.fill(tx + 1, y1 + 1, tx + 2, y1 + 2, borderColor);
            graphics.fill(tx, y1 + 2, tx + 1, y1 + 3, borderColor);
        }

        int lineY = y0 + Live2DDialogue.PADDING_Y;
        for (FormattedCharSequence line : wrapped) {
            graphics.text(font, line, x0 + Live2DDialogue.PADDING_X, lineY, textColor, true);
            lineY += font.lineHeight + Live2DDialogue.LINE_GAP;
        }
    }

    private static String resolvePlaceholders(String raw) {
        try {
            String resolved = PlaceholderParser.replacePlaceholders(raw);
            return resolved == null ? "" : resolved;
        } catch (RuntimeException | LinkageError failure) {
            FancyL2D.LOGGER.warn("Failed to parse FancyMenu placeholders in Live2D dialogue", failure);
            return raw;
        }
    }

    private Live2DDialogueRenderer() {}
}
