package com.aurelith.fancyl2d.client;

import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.ThreadLocalRandom;
import java.util.random.RandomGenerator;

/** Pure dialogue parsing, selection, timing, and speech-bubble layout helpers. */
final class Live2DDialogue {
    static final double DEFAULT_DURATION_SEC = 3.5;
    static final double MIN_DURATION_SEC = 0.5;
    static final double MAX_DURATION_SEC = 30.0;
    static final double FADE_IN_SEC = 0.18;
    static final double FADE_OUT_SEC = 0.35;

    static final int MAX_TEXT_WIDTH = 180;
    static final int PADDING_X = 7;
    static final int PADDING_Y = 5;
    static final int LINE_GAP = 2;
    static final int ANCHOR_GAP = 8;
    static final int SCREEN_MARGIN = 6;

    record Placement(int x, int y, int tailX, boolean showTail) {}

    static final class State {
        private int lastIndex = -1;
        private String activeText;
        private long shownAtNanos;
        private double durationSec = DEFAULT_DURATION_SEC;

        String trigger(List<String> lines, DialoguePlaybackMode mode, double durationSec) {
            return trigger(lines, mode, durationSec, System.nanoTime(), ThreadLocalRandom.current());
        }

        String trigger(List<String> lines, DialoguePlaybackMode mode, double durationSec,
                       long nowNanos, RandomGenerator rng) {
            if (lines == null || lines.isEmpty()) {
                activeText = null;
                return null;
            }
            int size = lines.size();
            int nextIndex;
            if (size == 1) {
                nextIndex = 0;
            } else if (mode == DialoguePlaybackMode.RANDOM) {
                if (lastIndex >= 0 && lastIndex < size) {
                    int r = rng.nextInt(size - 1);
                    nextIndex = r >= lastIndex ? r + 1 : r;
                } else {
                    nextIndex = rng.nextInt(size);
                }
            } else {
                nextIndex = (lastIndex < 0 || lastIndex >= size - 1) ? 0 : lastIndex + 1;
            }
            lastIndex = nextIndex;
            activeText = lines.get(nextIndex);
            shownAtNanos = nowNanos;
            this.durationSec = Double.isFinite(durationSec)
                ? Math.clamp(durationSec, MIN_DURATION_SEC, MAX_DURATION_SEC)
                : DEFAULT_DURATION_SEC;
            return activeText;
        }

        void clearActiveBubble() {
            activeText = null;
        }

        String activeText(long nowNanos) {
            if (activeText == null) return null;
            double elapsedSec = (nowNanos - shownAtNanos) / 1_000_000_000.0;
            if (elapsedSec >= durationSec) {
                activeText = null;
                return null;
            }
            return activeText;
        }

        float activeAlpha(long nowNanos) {
            if (activeText == null) return 0.0f;
            double elapsedSec = (nowNanos - shownAtNanos) / 1_000_000_000.0;
            if (elapsedSec >= durationSec) {
                activeText = null;
                return 0.0f;
            }
            return alpha(elapsedSec, durationSec);
        }
    }

    static List<String> parseLines(String raw) {
        if (raw == null || raw.isEmpty()) return List.of();
        String[] parts = raw.split("\\R", -1);
        var result = new ArrayList<String>(parts.length);
        for (String part : parts) {
            String trimmed = part.strip();
            if (!trimmed.isEmpty()) {
                result.add(trimmed);
            }
        }
        return result.isEmpty() ? List.of() : List.copyOf(result);
    }

    static String joinLines(List<String> lines) {
        if (lines == null || lines.isEmpty()) return "";
        return String.join("\n", lines);
    }

    static double durationSeconds(String input, double fallback) {
        return Live2DSettings.number(input, fallback, MIN_DURATION_SEC, MAX_DURATION_SEC);
    }

    static float alpha(double elapsedSec, double durationSec) {
        if (!Double.isFinite(elapsedSec) || !Double.isFinite(durationSec)
            || elapsedSec < 0.0 || elapsedSec >= durationSec || durationSec <= 0.0) {
            return 0.0f;
        }
        double fadeIn = Math.min(FADE_IN_SEC, durationSec * 0.25);
        double fadeOut = Math.min(FADE_OUT_SEC, durationSec * 0.35);
        if (fadeIn > 0.0 && elapsedSec < fadeIn) {
            return smoothstep(elapsedSec / fadeIn);
        }
        if (fadeOut > 0.0 && elapsedSec > durationSec - fadeOut) {
            return smoothstep((durationSec - elapsedSec) / fadeOut);
        }
        return 1.0f;
    }

    private static float smoothstep(double value) {
        double t = Math.clamp(value, 0.0, 1.0);
        return (float) (t * t * (3.0 - 2.0 * t));
    }

    static Placement placeBubble(int modelX, int modelY, int modelWidth,
                                 int bubbleWidth, int bubbleHeight,
                                 int screenWidth, int screenHeight) {
        int anchorCenterX = modelX + modelWidth / 2;
        int rawX = anchorCenterX - bubbleWidth / 2;
        int rawY = modelY - bubbleHeight - ANCHOR_GAP;
        int maxX = Math.max(SCREEN_MARGIN, screenWidth - bubbleWidth - SCREEN_MARGIN);
        int maxY = Math.max(SCREEN_MARGIN, screenHeight - bubbleHeight - SCREEN_MARGIN);
        int x = Math.clamp(rawX, SCREEN_MARGIN, maxX);
        int y = Math.clamp(rawY, SCREEN_MARGIN, maxY);
        boolean showTail = (y + bubbleHeight + 3 <= modelY + 4);
        int minTailX = x + 6;
        int maxTailX = Math.max(minTailX, x + bubbleWidth - 6);
        int tailX = Math.clamp(anchorCenterX, minTailX, maxTailX);
        return new Placement(x, y, tailX, showTail);
    }

    private Live2DDialogue() {}
}
