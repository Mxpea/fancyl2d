package com.aurelith.fancyl2d.client;

import java.util.Locale;

enum DialoguePlaybackMode {
    SEQUENTIAL("sequential"),
    RANDOM("random");

    static final DialoguePlaybackMode DEFAULT = SEQUENTIAL;

    final String id;

    DialoguePlaybackMode(String id) {
        this.id = id;
    }

    static DialoguePlaybackMode fromId(String id) {
        if (id == null) return DEFAULT;
        return "random".equals(id.trim().toLowerCase(Locale.ROOT)) ? RANDOM : SEQUENTIAL;
    }
}
