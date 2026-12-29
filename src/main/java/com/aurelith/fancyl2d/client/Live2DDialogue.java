package com.aurelith.fancyl2d.client;

import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.ThreadLocalRandom;
import java.util.function.UnaryOperator;
import java.util.random.RandomGenerator;

/** Pure dialogue parsing, selection, timing, and speech-bubble layout helpers. */
final class Live2DDialogue {
    static final double DEFAULT_DURATION_SEC = 3.5;
    static final double MIN_DURATION_SEC = 0.5;
    static final double MAX_DURATION_SEC = 30.0;
    static final double FADE_IN_SEC = 0.18;
    static final double FADE_OUT_SEC = 0.35;
    static final long PLACEHOLDER_REFRESH_INTERVAL_NANOS = 150_000_000L; // ~6.7 Hz

    static final int MAX_TEXT_WIDTH = 180;
    static final int PADDING_X = 7;
    static final int PADDING_Y = 5;
    static final int LINE_GAP = 2;
    static final int ANCHOR_GAP = 8;
    static final int SCREEN_MARGIN = 6;

    enum TailPosition { NONE, BOTTOM, TOP }

    record Placement(int x, int y, int tailX, TailPosition tail) {
        boolean showTail() {
            return tail == TailPosition.BOTTOM;
        }
    }

    static final class State {
        private int lastIndex = -1;
        private String activeText;
        private String cachedResolvedText;
        private long lastResolvedAtNanos;
        private boolean hasResolvedCache;
        private long shownAtNanos;
        private double durationSec = DEFAULT_DURATION_SEC;

        String trigger(List<String> lines, DialoguePlaybackMode mode, double durationSec) {
            return trigger(lines, mode, durationSec, System.nanoTime(), ThreadLocalRandom.current());
        }

        String trigger(List<String> lines, DialoguePlaybackMode mode, double durationSec,
                       long nowNanos, RandomGenerator rng) {
            invalidateResolvedCache();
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
            invalidateResolvedCache();
        }

        private void invalidateResolvedCache() {
            cachedResolvedText = null;
            hasResolvedCache = false;
            lastResolvedAtNanos = 0L;
        }

        String activeText(long nowNanos) {
            if (activeText == null) return null;
            double elapsedSec = (nowNanos - shownAtNanos) / 1_000_000_000.0;
            if (elapsedSec >= durationSec) {
                clearActiveBubble();
                return null;
            }
            return activeText;
        }

        String resolveActiveText(long nowNanos, UnaryOperator<String> resolver) {
            String raw = activeText(nowNanos);
            if (raw == null || raw.isEmpty()) return null;
            if (hasResolvedCache && nowNanos - lastResolvedAtNanos < PLACEHOLDER_REFRESH_INTERVAL_NANOS) {
                return cachedResolvedText;
            }
            String resolved = resolver.apply(raw);
            cachedResolvedText = resolved;
            lastResolvedAtNanos = nowNanos;
            hasResolvedCache = true;
            return resolved;
        }

        float activeAlpha(long nowNanos) {
            if (activeText == null) return 0.0f;
            double elapsedSec = (nowNanos - shownAtNanos) / 1_000_000_000.0;
            if (elapsedSec >= durationSec) {
                clearActiveBubble();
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

    static int maxBubbleLines(int screenHeight, int lineHeight) {
        int safeLineHeight = Math.max(1, lineHeight);
        int available = screenHeight - 2 * SCREEN_MARGIN - 2 * PADDING_Y;
        if (available <= safeLineHeight) {
            return 1;
        }
        return 1 + (available - safeLineHeight) / (safeLineHeight + LINE_GAP);
    }

    static Placement placeBubble(int modelX, int modelY, int modelWidth, int modelHeight,
                                 int bubbleWidth, int bubbleHeight,
                                 int screenWidth, int screenHeight) {
        int anchorCenterX = modelX + modelWidth / 2;
        int maxX = Math.max(SCREEN_MARGIN, screenWidth - bubbleWidth - SCREEN_MARGIN);
        int maxY = Math.max(SCREEN_MARGIN, screenHeight - bubbleHeight - SCREEN_MARGIN);
        int centeredX = Math.clamp(anchorCenterX - bubbleWidth / 2, SCREEN_MARGIN, maxX);

        // 1. Prefer above the model.
        int aboveY = modelY - bubbleHeight - ANCHOR_GAP;
        if (aboveY >= SCREEN_MARGIN) {
            int y = Math.clamp(aboveY, SCREEN_MARGIN, maxY);
            int tailX = clampTailX(anchorCenterX, centeredX, bubbleWidth);
            return new Placement(centeredX, y, tailX, TailPosition.BOTTOM);
        }

        // 2. Fall back below the model if top space is insufficient.
        int belowY = modelY + Math.max(0, modelHeight) + ANCHOR_GAP;
        if (belowY + bubbleHeight <= screenHeight - SCREEN_MARGIN) {
            int y = Math.clamp(belowY, SCREEN_MARGIN, maxY);
            int tailX = clampTailX(anchorCenterX, centeredX, bubbleWidth);
            return new Placement(centeredX, y, tailX, TailPosition.TOP);
        }

        // 3. Fall back to the wider horizontal side beside the model to avoid covering the face.
        int rightX = modelX + Math.max(0, modelWidth) + ANCHOR_GAP;
        int leftX = modelX - bubbleWidth - ANCHOR_GAP;
        boolean fitsRight = rightX + bubbleWidth <= screenWidth - SCREEN_MARGIN;
        boolean fitsLeft = leftX >= SCREEN_MARGIN;
        if (fitsRight || fitsLeft) {
            int sideY = Math.clamp(modelY + Math.min(Math.max(0, modelHeight) / 4, 24), SCREEN_MARGIN, maxY);
            int rightSpace = screenWidth - (modelX + Math.max(0, modelWidth));
            int leftSpace = modelX;
            int sideX = (fitsRight && (!fitsLeft || rightSpace >= leftSpace)) ? rightX : leftX;
            return new Placement(Math.clamp(sideX, SCREEN_MARGIN, maxX), sideY, anchorCenterX, TailPosition.NONE);
        }

        // 4. Last resort: clamp inside the viewport without a pointer tail.
        int clampedY = Math.clamp(aboveY, SCREEN_MARGIN, maxY);
        return new Placement(centeredX, clampedY, clampTailX(anchorCenterX, centeredX, bubbleWidth), TailPosition.NONE);
    }

    private static int clampTailX(int anchorCenterX, int bubbleX, int bubbleWidth) {
        int minTailX = bubbleX + 6;
        int maxTailX = Math.max(minTailX, bubbleX + bubbleWidth - 6);
        return Math.clamp(anchorCenterX, minTailX, maxTailX);
    }

    private Live2DDialogue() {}
}
