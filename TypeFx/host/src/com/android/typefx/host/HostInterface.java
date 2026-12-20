/*
 * SPDX-FileCopyrightText: 2026 The Shinkai Project
 * SPDX-License-Identifier: Apache-2.0
 */
package com.android.typefx.host;

import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.ApplicationInfo;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.os.ParcelFileDescriptor;
import android.text.Layout;
import android.util.Log;
import android.view.View;
import android.view.inputmethod.CursorAnchorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.TextView;

import com.android.internal.widget.typefx.TypeFx;

import io.github.libxposed.api.XposedInterface;

import java.io.FileNotFoundException;
import java.lang.reflect.Constructor;
import java.lang.reflect.Executable;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;

/**
 * The libxposed API as far as the framework supports it: hooks on the methods that call
 * TypeFx's hook points (see {@link TypeFx}), logging and read-only remote preferences.
 * Hooking any other method does nothing and is logged once.
 */
final class HostInterface implements XposedInterface {
    private static final Executable[] POINTS = new Executable[TypeFx.HOOK_COUNT];
    /** Registered hooks per hook point, highest priority first. */
    private static final List<List<Entry>> HOOKS = new ArrayList<>();

    static {
        try {
            POINTS[TypeFx.TEXT_VIEW_ON_DRAW] =
                    TextView.class.getDeclaredMethod("onDraw", Canvas.class);
            POINTS[TypeFx.LAYOUT_DRAW] = Layout.class.getDeclaredMethod("draw", Canvas.class);
            POINTS[TypeFx.LAYOUT_DRAW_HIGHLIGHT] = Layout.class.getDeclaredMethod("draw",
                    Canvas.class, Path.class, Paint.class, int.class);
            POINTS[TypeFx.LAYOUT_DRAW_TEXT] =
                    Layout.class.getDeclaredMethod("drawText", Canvas.class);
            POINTS[TypeFx.IMM_SHOW_SOFT_INPUT] = InputMethodManager.class.getDeclaredMethod(
                    "showSoftInput", View.class, int.class);
            POINTS[TypeFx.IMM_RESTART_INPUT] =
                    InputMethodManager.class.getDeclaredMethod("restartInput", View.class);
            POINTS[TypeFx.IMM_UPDATE_SELECTION] = InputMethodManager.class.getDeclaredMethod(
                    "updateSelection", View.class, int.class, int.class, int.class, int.class);
            POINTS[TypeFx.IMM_UPDATE_CURSOR_ANCHOR_INFO] =
                    InputMethodManager.class.getDeclaredMethod("updateCursorAnchorInfo",
                            View.class, CursorAnchorInfo.class);
        } catch (NoSuchMethodException e) {
            throw new IllegalStateException(e);
        }
        for (int i = 0; i < TypeFx.HOOK_COUNT; i++) HOOKS.add(new ArrayList<>());
    }

    private final Context mContext;
    private final ApplicationInfo mModuleInfo;

    HostInterface(Context context, ApplicationInfo moduleInfo) {
        mContext = context;
        mModuleInfo = moduleInfo;
    }

    @Override
    public String getFrameworkName() {
        return "TypeFx host";
    }

    @Override
    public String getFrameworkVersion() {
        return "1.0";
    }

    @Override
    public long getFrameworkVersionCode() {
        return 1;
    }

    @Override
    public long getFrameworkProperties() {
        return PROP_CAP_REMOTE;
    }

    @Override
    public HookBuilder hook(Executable origin) {
        int point = -1;
        for (int i = 0; i < POINTS.length; i++) {
            if (POINTS[i].equals(origin)) point = i;
        }
        if (point < 0) Log.w(Host.TAG, "Cannot hook " + origin + ", no hook point");
        return new Builder(origin, point);
    }

    @Override
    public HookBuilder hookClassInitializer(Class<?> origin) {
        Log.w(Host.TAG, "Cannot hook the initializer of " + origin);
        return new Builder(null, -1);
    }

    @Override
    public boolean deoptimize(Executable executable) {
        return false;
    }

    @Override
    public Invoker<?, Method> getInvoker(Method method) {
        return new MethodInvoker(method);
    }

    @Override
    public <T> CtorInvoker<T> getInvoker(Constructor<T> constructor) {
        return new ConstructorInvoker<>(constructor);
    }

    @Override
    public void log(int priority, String tag, String msg) {
        Log.println(priority, tag, msg);
    }

    @Override
    public void log(int priority, String tag, String msg, Throwable tr) {
        Log.println(priority, tag, msg + '\n' + Log.getStackTraceString(tr));
    }

    @Override
    public ApplicationInfo getModuleApplicationInfo() {
        return mModuleInfo;
    }

    @Override
    public SharedPreferences getRemotePreferences(String group) {
        return ModulePrefs.get(mContext);
    }

    @Override
    public String[] listRemoteFiles() {
        return new String[0];
    }

    @Override
    public ParcelFileDescriptor openRemoteFile(String name) throws FileNotFoundException {
        throw new FileNotFoundException(name);
    }

    /** Publishes the current hooks of {@code point} to the framework. */
    private static void publish(int point) {
        List<Entry> list = HOOKS.get(point);
        if (list.isEmpty()) {
            TypeFx.register(point, null);
            return;
        }
        Hooker[] hookers = new Hooker[list.size()];
        for (int i = 0; i < hookers.length; i++) hookers[i] = list.get(i).hooker;
        Executable exe = POINTS[point];
        TypeFx.register(point, (self, args, original) ->
                new HostChain(exe, hookers, 0, self, args, original).run());
    }

    /** One registered hook. */
    private static final class Entry implements HookHandle {
        final Executable executable;
        final int point;
        final int priority;
        final String id;
        volatile Hooker hooker;

        Entry(Executable executable, int point, int priority, String id, Hooker hooker) {
            this.executable = executable;
            this.point = point;
            this.priority = priority;
            this.id = id;
            this.hooker = hooker;
        }

        @Override
        public Executable getExecutable() {
            return executable;
        }

        @Override
        public void unhook() {
            if (point < 0) return;
            synchronized (HOOKS) {
                if (HOOKS.get(point).remove(this)) publish(point);
            }
        }

        @Override
        public String getId() {
            return id;
        }

        @Override
        public HookHandle replaceHook(Hooker newHooker) {
            hooker = newHooker;
            if (point >= 0) {
                synchronized (HOOKS) {
                    publish(point);
                }
            }
            return this;
        }
    }

    private static final class Builder implements HookBuilder {
        private final Executable mExecutable;
        private final int mPoint;
        private int mPriority = PRIORITY_DEFAULT;
        private String mId;

        Builder(Executable executable, int point) {
            mExecutable = executable;
            mPoint = point;
        }

        @Override
        public HookBuilder setPriority(int priority) {
            mPriority = priority;
            return this;
        }

        @Override
        public HookBuilder setExceptionMode(ExceptionMode mode) {
            return this;
        }

        @Override
        public HookBuilder setId(String id) {
            mId = id;
            return this;
        }

        @Override
        public HookHandle intercept(Hooker hooker) {
            Entry e = new Entry(mExecutable, mPoint, mPriority, mId, hooker);
            if (mPoint >= 0) {
                synchronized (HOOKS) {
                    List<Entry> list = HOOKS.get(mPoint);
                    list.add(e);
                    list.sort(Comparator.comparingInt((Entry x) -> x.priority).reversed());
                    publish(mPoint);
                }
            }
            return e;
        }
    }

    private static final class MethodInvoker implements Invoker<MethodInvoker, Method> {
        private final Method mMethod;

        MethodInvoker(Method method) {
            mMethod = method;
            mMethod.setAccessible(true);
        }

        @Override
        public MethodInvoker setType(Type type) {
            return this;
        }

        @Override
        public Object invoke(Object thisObject, Object... args)
                throws InvocationTargetException, IllegalAccessException {
            return mMethod.invoke(thisObject, args);
        }

        @Override
        public Object invokeSpecial(Object thisObject, Object... args)
                throws InvocationTargetException, IllegalAccessException {
            return mMethod.invoke(thisObject, args);
        }
    }

    private static final class ConstructorInvoker<T> implements CtorInvoker<T> {
        private final Constructor<T> mConstructor;

        ConstructorInvoker(Constructor<T> constructor) {
            mConstructor = constructor;
            mConstructor.setAccessible(true);
        }

        @Override
        public CtorInvoker<T> setType(Type type) {
            return this;
        }

        @Override
        public Object invoke(Object thisObject, Object... args) {
            throw new UnsupportedOperationException("invoke on a constructor");
        }

        @Override
        public Object invokeSpecial(Object thisObject, Object... args) {
            throw new UnsupportedOperationException("invokeSpecial on a constructor");
        }

        @Override
        public T newInstance(Object... args) throws InvocationTargetException,
                IllegalAccessException, InstantiationException {
            return mConstructor.newInstance(args);
        }

        @Override
        public <U> U newInstanceSpecial(Class<U> subClass, Object... args) {
            throw new UnsupportedOperationException("newInstanceSpecial");
        }
    }
}
