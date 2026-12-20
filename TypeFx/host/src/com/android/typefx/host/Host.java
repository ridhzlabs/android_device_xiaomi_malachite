/*
 * SPDX-FileCopyrightText: 2026 The Shinkai Project
 * SPDX-License-Identifier: Apache-2.0
 */
package com.android.typefx.host;

import android.app.AppComponentFactory;
import android.app.Application;
import android.content.pm.ApplicationInfo;
import android.os.Bundle;
import android.os.IBinder;
import android.util.Log;

import dalvik.system.PathClassLoader;

import io.github.libxposed.api.XposedModule;
import io.github.libxposed.api.XposedModuleInterface;

import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * Entry points called by the framework (com.android.internal.widget.typefx.TypeFx) through
 * reflection. Loaded from /system_ext/framework/typefx-host.jar, so it is platform code and the
 * libxposed API it carries stays out of the boot class path (and out of LSPosed's way).
 */
public final class Host {
    private Host() {}

    static final String TAG = "TypeFx";
    private static final String INIT_LIST = "META-INF/xposed/java_init.list";

    /**
     * Loads the module from its installed APK into this app process and runs its entry
     * classes, which register their hooks with the framework.
     */
    public static void attach(Application app, String pkg, String apk, String libDir)
            throws Exception {
        ClassLoader loader = new PathClassLoader(apk, libDir, Host.class.getClassLoader());
        ApplicationInfo moduleInfo = new ApplicationInfo();
        moduleInfo.packageName = pkg;
        moduleInfo.sourceDir = apk;
        moduleInfo.publicSourceDir = apk;
        moduleInfo.nativeLibraryDir = libDir;
        Params params = new Params(app);
        for (String name : readEntries(apk)) {
            Class<?> c = loader.loadClass(name);
            if (!XposedModule.class.isAssignableFrom(c)) {
                Log.w(TAG, name + " is not an XposedModule");
                continue;
            }
            XposedModule module = (XposedModule) c.getDeclaredConstructor().newInstance();
            module.attachFramework(new HostInterface(app, moduleInfo), () -> { });
            module.onModuleLoaded(params);
            module.onPackageLoaded(params);
            module.onPackageReady(params);
        }
    }

    /**
     * In the module's own process: hands its settings screen an Xposed service binder through
     * the provider libxposed-service puts in the APK, so it can save its settings.
     */
    public static void bridge(Application app, IBinder typeFxService) {
        Bundle extras = new Bundle();
        extras.putBinder("binder", new ServiceBridge(app, typeFxService));
        app.getContentResolver().call(app.getPackageName() + ".XposedService", "SendBinder",
                null, extras);
    }

    private static List<String> readEntries(String apk) throws Exception {
        List<String> names = new ArrayList<>();
        try (ZipFile zip = new ZipFile(apk)) {
            ZipEntry e = zip.getEntry(INIT_LIST);
            if (e == null) return names;
            try (BufferedReader r = new BufferedReader(new InputStreamReader(
                    zip.getInputStream(e), StandardCharsets.UTF_8))) {
                for (String line; (line = r.readLine()) != null; ) {
                    line = line.trim();
                    if (!line.isEmpty() && !line.startsWith("#")) names.add(line);
                }
            }
        }
        return names;
    }

    /** What a module learns about the process it is loaded into: one app package. */
    private static final class Params implements XposedModuleInterface.PackageReadyParam,
            XposedModuleInterface.ModuleLoadedParam {
        private final Application mApp;

        Params(Application app) {
            mApp = app;
        }

        @Override
        public boolean isSystemServer() {
            return false;
        }

        @Override
        public String getProcessName() {
            return Application.getProcessName();
        }

        @Override
        public String getPackageName() {
            return mApp.getPackageName();
        }

        @Override
        public ApplicationInfo getApplicationInfo() {
            return mApp.getApplicationInfo();
        }

        @Override
        public boolean isFirstPackage() {
            return true;
        }

        @Override
        public ClassLoader getDefaultClassLoader() {
            return mApp.getClassLoader();
        }

        @Override
        public ClassLoader getClassLoader() {
            return mApp.getClassLoader();
        }

        @Override
        public AppComponentFactory getAppComponentFactory() {
            return null;
        }
    }
}
