/*
 * SPDX-FileCopyrightText: 2026 The Shinkai Project
 * SPDX-License-Identifier: Apache-2.0
 */
package com.android.typefx.host;

import android.util.Log;

import com.android.internal.widget.typefx.TypeFx;

import io.github.libxposed.api.XposedInterface;

import java.lang.reflect.Executable;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/**
 * One call through a hook point: each hooker gets a chain whose proceed() runs the next hooker,
 * and the last one runs the original method body.
 *
 * <p>A hooker that throws never breaks the app: if it had not proceeded yet, the original runs
 * without it; if the original itself threw, that exception is what the caller sees.
 */
final class HostChain implements XposedInterface.Chain {
    private static volatile boolean sWarned;

    private final Executable mExecutable;
    private final XposedInterface.Hooker[] mHookers;
    private final int mIndex;
    private final Object mSelf;
    private final Object[] mArgs;
    private final TypeFx.Original mOriginal;

    private boolean mProceeded;
    private boolean mOriginalThrew;
    private Object mResult;

    HostChain(Executable executable, XposedInterface.Hooker[] hookers, int index, Object self,
            Object[] args, TypeFx.Original original) {
        mExecutable = executable;
        mHookers = hookers;
        mIndex = index;
        mSelf = self;
        mArgs = args;
        mOriginal = original;
    }

    Object run() throws Throwable {
        try {
            return mHookers[mIndex].intercept(this);
        } catch (Throwable t) {
            if (mOriginalThrew) throw t;
            if (!sWarned) {
                sWarned = true;
                Log.w(Host.TAG, "Hook on " + mExecutable + " failed", t);
            }
            return mProceeded ? mResult : next(mSelf, mArgs);
        }
    }

    private Object next(Object self, Object[] args) throws Throwable {
        if (mIndex + 1 < mHookers.length) {
            return new HostChain(mExecutable, mHookers, mIndex + 1, self, args, mOriginal).run();
        }
        return mOriginal.call(self, args);
    }

    @Override
    public Executable getExecutable() {
        return mExecutable;
    }

    @Override
    public Object getThisObject() {
        return mSelf;
    }

    @Override
    public List<Object> getArgs() {
        return Collections.unmodifiableList(Arrays.asList(mArgs));
    }

    @Override
    public Object getArg(int index) {
        return mArgs[index];
    }

    @Override
    public Object proceed() throws Throwable {
        return proceedWith(mSelf, mArgs);
    }

    @Override
    public Object proceed(Object[] args) throws Throwable {
        return proceedWith(mSelf, args);
    }

    @Override
    public Object proceedWith(Object thisObject) throws Throwable {
        return proceedWith(thisObject, mArgs);
    }

    @Override
    public Object proceedWith(Object thisObject, Object[] args) throws Throwable {
        mProceeded = true;
        try {
            mResult = next(thisObject, args);
            return mResult;
        } catch (Throwable t) {
            mOriginalThrew = true;
            throw t;
        }
    }
}
