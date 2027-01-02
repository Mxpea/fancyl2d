package com.aurelith.fancyl2d.client;

import java.util.Locale;

/** Serializable interaction action bound to left- or right-click on a Live2D element. */
record Live2DClickAction(Kind kind, String target, int index) {
    enum Kind {
        NONE,
        DEFAULT,
        SQUASH_BLINK,
        DIALOGUE,
        MOTION,
        EXPRESSION
    }

    static final Live2DClickAction NONE = new Live2DClickAction(Kind.NONE, null, -1);
    static final Live2DClickAction DEFAULT = new Live2DClickAction(Kind.DEFAULT, null, -1);
    static final Live2DClickAction SQUASH_BLINK = new Live2DClickAction(Kind.SQUASH_BLINK, null, -1);
    static final Live2DClickAction DIALOGUE = new Live2DClickAction(Kind.DIALOGUE, null, -1);
    static final Live2DClickAction RANDOM_MOTION = new Live2DClickAction(Kind.MOTION, null, -1);
    static final Live2DClickAction RANDOM_EXPRESSION = new Live2DClickAction(Kind.EXPRESSION, null, -1);

    static final Live2DClickAction DEFAULT_LEFT = NONE;
    static final Live2DClickAction DEFAULT_RIGHT = DIALOGUE;

    private static final String PREFIX_MOTION_ITEM = "motion_item:";
    private static final String PREFIX_MOTION_GROUP = "motion_group:";
    private static final String PREFIX_EXPRESSION = "expression:";

    static Live2DClickAction motionGroup(String group) {
        return group == null ? RANDOM_MOTION : new Live2DClickAction(Kind.MOTION, group, -1);
    }

    static Live2DClickAction motionItem(String group, int index) {
        return (group == null || index < 0) ? motionGroup(group) : new Live2DClickAction(Kind.MOTION, group, index);
    }

    static Live2DClickAction expression(String name) {
        return (name == null || name.isEmpty()) ? RANDOM_EXPRESSION : new Live2DClickAction(Kind.EXPRESSION, name, -1);
    }

    boolean usesNativeTapFallback() {
        return kind == Kind.DEFAULT;
    }

    String serialize() {
        return switch (kind) {
            case NONE -> "none";
            case DEFAULT -> "default";
            case SQUASH_BLINK -> "squash_blink";
            case DIALOGUE -> "dialogue";
            case MOTION -> {
                if (target == null) {
                    yield "motion";
                }
                if (index < 0) {
                    yield PREFIX_MOTION_GROUP + target;
                }
                yield PREFIX_MOTION_ITEM + index + ":" + target;
            }
            case EXPRESSION -> (target == null || target.isEmpty()) ? "expression" : PREFIX_EXPRESSION + target;
        };
    }

    static Live2DClickAction fromId(String raw, Live2DClickAction fallback) {
        if (raw == null) {
            return fallback;
        }
        if (raw.startsWith(PREFIX_MOTION_ITEM)) {
            String rest = raw.substring(PREFIX_MOTION_ITEM.length());
            int sep = rest.indexOf(':');
            if (sep <= 0) {
                return fallback;
            }
            try {
                int parsedIndex = Integer.parseInt(rest.substring(0, sep));
                if (parsedIndex < 0) {
                    return fallback;
                }
                return motionItem(rest.substring(sep + 1), parsedIndex);
            } catch (NumberFormatException ex) {
                return fallback;
            }
        }
        if (raw.startsWith(PREFIX_MOTION_GROUP)) {
            return motionGroup(raw.substring(PREFIX_MOTION_GROUP.length()));
        }
        if (raw.startsWith(PREFIX_EXPRESSION)) {
            return expression(raw.substring(PREFIX_EXPRESSION.length()));
        }
        return switch (raw.trim().toLowerCase(Locale.ROOT)) {
            case "none" -> NONE;
            case "default" -> DEFAULT;
            case "squash_blink" -> SQUASH_BLINK;
            case "dialogue" -> DIALOGUE;
            case "motion" -> RANDOM_MOTION;
            case "expression" -> RANDOM_EXPRESSION;
            default -> fallback;
        };
    }

    static Live2DClickAction resolveLeft(String rawLeft, boolean legacyInteractive) {
        if (rawLeft != null) {
            return fromId(rawLeft, DEFAULT_LEFT);
        }
        return legacyInteractive ? DEFAULT : NONE;
    }

    static Live2DClickAction resolveRight(String rawRight) {
        return rawRight != null ? fromId(rawRight, DEFAULT_RIGHT) : DEFAULT_RIGHT;
    }
}
