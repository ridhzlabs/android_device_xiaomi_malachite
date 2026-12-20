/*
 * SPDX-FileCopyrightText: libxposed contributors (github.com/libxposed/api)
 * SPDX-License-Identifier: Apache-2.0
 */
package io.github.libxposed.api.error;

/**
 * Thrown to indicate that the Xposed framework function is broken.
 */
public class XposedFrameworkError extends Error {

    public XposedFrameworkError(String message) {
        super(message);
    }

    public XposedFrameworkError(String message, Throwable cause) {
        super(message, cause);
    }

    public XposedFrameworkError(Throwable cause) {
        super(cause);
    }
}
