package com.aurelith.fancyl2d.client;

enum Live2DLoadStatus {
    READY(null),
    WAITING(null),
    PLATFORM_UNSUPPORTED("fancyl2d.platform_unsupported"),
    NATIVE_FAILED("fancyl2d.native_failed"),
    CORE_DOWNLOAD_FAILED("fancyl2d.core_download_failed");

    final String errorMessage;

    Live2DLoadStatus(String errorMessage) {
        this.errorMessage = errorMessage;
    }
}
