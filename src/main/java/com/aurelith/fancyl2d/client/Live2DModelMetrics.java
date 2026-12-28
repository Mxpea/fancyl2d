package com.aurelith.fancyl2d.client;

import java.util.concurrent.ConcurrentHashMap;

/** Pure framing math and thread-safe cache for model canvas/cropped aspect ratios. */
final class Live2DModelMetrics {
    private static final int MIN_ELEMENT_SIZE = 16;
    private static final double ASPECT_TOLERANCE = 0.015;
    private static final ConcurrentHashMap<String, AspectRatios> CACHE = new ConcurrentHashMap<>();

    record AspectRatios(float canvas, float cropped) {
        float active(boolean autoCrop) {
            return autoCrop && cropped > 0.0f ? cropped : canvas;
        }
    }

    record FittedBounds(int x, int y, int width, int height) {}

    static void record(String modelId, float canvasAspect, float croppedAspect) {
        if (modelId == null || modelId.isBlank()) return;
        if (!isValidAspect(canvasAspect)) return;
        float safeCropped = isValidAspect(croppedAspect) ? croppedAspect : canvasAspect;
        CACHE.put(ModelSource.normalizeId(modelId), new AspectRatios(canvasAspect, safeCropped));
    }

    static AspectRatios cached(String modelId) {
        if (modelId == null || modelId.isBlank()) return null;
        return CACHE.get(ModelSource.normalizeId(modelId));
    }

    static FittedBounds fitBounds(int x, int y, int width, int height, float targetAspect) {
        if (width <= 0 || height <= 0 || !isValidAspect(targetAspect)) {
            return new FittedBounds(x, y, width, height);
        }
        double currentAspect = (double) width / height;
        if (Math.abs(currentAspect - targetAspect) / targetAspect < ASPECT_TOLERANCE) {
            return new FittedBounds(x, y, width, height);
        }
        int newW;
        int newH;
        if (currentAspect > targetAspect) {
            newH = height;
            newW = Math.clamp(
                (int) Math.round(height * (double) targetAspect),
                Math.min(width, MIN_ELEMENT_SIZE),
                width);
        } else {
            newW = width;
            newH = Math.clamp(
                (int) Math.round(width / (double) targetAspect),
                Math.min(height, MIN_ELEMENT_SIZE),
                height);
        }
        int newX = x + (width - newW) / 2;
        int newY = y + (height - newH) / 2;
        return new FittedBounds(newX, newY, newW, newH);
    }

    private static boolean isValidAspect(float aspect) {
        return Float.isFinite(aspect) && aspect > 0.05f && aspect < 20.0f;
    }

    private Live2DModelMetrics() {}
}
