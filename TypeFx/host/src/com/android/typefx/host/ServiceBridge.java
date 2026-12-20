/*
 * SPDX-FileCopyrightText: 2026 The Shinkai Project
 * SPDX-License-Identifier: Apache-2.0
 */
package com.android.typefx.host;

import android.content.Context;
import android.os.Binder;
import android.os.Bundle;
import android.os.IBinder;
import android.os.Parcel;
import android.os.Parcelable;
import android.os.RemoteException;
import android.provider.Settings;
import android.util.Log;

import com.android.internal.widget.typefx.TypeFx;

import java.io.Serializable;
import java.util.Collection;
import java.util.Collections;
import java.util.HashMap;
import java.util.Map;
import java.util.TreeMap;
import java.util.regex.Pattern;

/**
 * The libxposed-service IXposedService the TypeFx app's settings screen talks to, served inside
 * the TypeFx app's own process. Only remote preferences are supported: changes are applied to
 * the current settings and sent to TypeFxService as key=value pairs, so the Bundles of
 * serialized maps the library sends are never unpacked outside the app.
 */
final class ServiceBridge extends Binder {
    private static final String DESCRIPTOR = "io.github.libxposed.service.IXposedService";
    private static final int API_VERSION = 102;
    private static final long PROP_CAP_REMOTE = 1L << 1;
    private static final Pattern KEY = Pattern.compile("[A-Za-z0-9_.]{1,64}");
    private static final Pattern VALUE = Pattern.compile("[A-Za-z0-9_.+-]{0,32}");

    // Transaction codes: FIRST_CALL_TRANSACTION + the ids in IXposedService.aidl.
    private static final int GET_API_VERSION = FIRST_CALL_TRANSACTION + 1;
    private static final int GET_FRAMEWORK_NAME = FIRST_CALL_TRANSACTION + 2;
    private static final int GET_FRAMEWORK_VERSION = FIRST_CALL_TRANSACTION + 3;
    private static final int GET_FRAMEWORK_VERSION_CODE = FIRST_CALL_TRANSACTION + 4;
    private static final int GET_FRAMEWORK_PROPERTIES = FIRST_CALL_TRANSACTION + 5;
    private static final int GET_SCOPE = FIRST_CALL_TRANSACTION + 10;
    private static final int REQUEST_SCOPE = FIRST_CALL_TRANSACTION + 11;
    private static final int REMOVE_SCOPE = FIRST_CALL_TRANSACTION + 12;
    private static final int GET_RUNNING_TARGETS = FIRST_CALL_TRANSACTION + 13;
    private static final int HOT_RELOAD_MODULE = FIRST_CALL_TRANSACTION + 14;
    private static final int REQUEST_REMOTE_PREFERENCES = FIRST_CALL_TRANSACTION + 20;
    private static final int UPDATE_REMOTE_PREFERENCES = FIRST_CALL_TRANSACTION + 21;
    private static final int DELETE_REMOTE_PREFERENCES = FIRST_CALL_TRANSACTION + 22;
    private static final int LIST_REMOTE_FILES = FIRST_CALL_TRANSACTION + 30;
    private static final int OPEN_REMOTE_FILE = FIRST_CALL_TRANSACTION + 31;
    private static final int DELETE_REMOTE_FILE = FIRST_CALL_TRANSACTION + 32;

    private final Context mContext;
    private final IBinder mService;

    ServiceBridge(Context context, IBinder typeFxService) {
        mContext = context.getApplicationContext();
        mService = typeFxService;
    }

    @Override
    protected boolean onTransact(int code, Parcel data, Parcel reply, int flags)
            throws RemoteException {
        if (code < FIRST_CALL_TRANSACTION || code > LAST_CALL_TRANSACTION) {
            return super.onTransact(code, data, reply, flags);
        }
        data.enforceInterface(DESCRIPTOR);
        switch (code) {
            case GET_API_VERSION:
                reply.writeNoException();
                reply.writeInt(API_VERSION);
                return true;
            case GET_FRAMEWORK_NAME:
                reply.writeNoException();
                reply.writeString("TypeFx host");
                return true;
            case GET_FRAMEWORK_VERSION:
                reply.writeNoException();
                reply.writeString("1.0");
                return true;
            case GET_FRAMEWORK_VERSION_CODE:
                reply.writeNoException();
                reply.writeLong(1);
                return true;
            case GET_FRAMEWORK_PROPERTIES:
                reply.writeNoException();
                reply.writeLong(PROP_CAP_REMOTE);
                return true;
            case GET_SCOPE:
                // Every app is in scope; there is nothing to choose.
                reply.writeNoException();
                reply.writeStringList(Collections.emptyList());
                return true;
            case REQUEST_SCOPE: // oneway
                return true;
            case REMOVE_SCOPE:
                reply.writeNoException();
                return true;
            case GET_RUNNING_TARGETS:
                reply.writeNoException();
                reply.writeInt(0); // empty list
                return true;
            case HOT_RELOAD_MODULE:
            case OPEN_REMOTE_FILE:
                reply.writeException(new UnsupportedOperationException("Not supported"));
                return true;
            case REQUEST_REMOTE_PREFERENCES: {
                data.readString(); // group: the module has one set of settings
                Bundle out = new Bundle();
                out.putSerializable("map", new HashMap<>(current()));
                reply.writeNoException();
                reply.writeTypedObject(out, Parcelable.PARCELABLE_WRITE_RETURN_VALUE);
                return true;
            }
            case UPDATE_REMOTE_PREFERENCES: {
                data.readString();
                Bundle diff = data.readTypedObject(Bundle.CREATOR);
                try {
                    save(apply(current(), diff));
                    reply.writeNoException();
                } catch (RuntimeException e) {
                    Log.w(Host.TAG, "Cannot save TypeFx settings", e);
                    reply.writeException(e);
                }
                return true;
            }
            case DELETE_REMOTE_PREFERENCES:
                data.readString();
                try {
                    save(Collections.emptyMap());
                    reply.writeNoException();
                } catch (RuntimeException e) {
                    reply.writeException(e);
                }
                return true;
            case LIST_REMOTE_FILES:
                reply.writeNoException();
                reply.writeStringArray(new String[0]);
                return true;
            case DELETE_REMOTE_FILE:
                reply.writeNoException();
                reply.writeBoolean(false);
                return true;
            default:
                return super.onTransact(code, data, reply, flags);
        }
    }

    private Map<String, Object> current() {
        return ModulePrefs.parse(Settings.Global.getString(mContext.getContentResolver(),
                TypeFx.SETTING));
    }

    /** Applies a RemotePreferences commit: "clear", "delete" (keys) and "put" (values). */
    private static Map<String, Object> apply(Map<String, Object> map, Bundle diff) {
        if (diff == null) return map;
        diff.setClassLoader(ServiceBridge.class.getClassLoader());
        if (diff.getBoolean("clear")) map.clear();
        Serializable delete = diff.getSerializable("delete");
        if (delete instanceof Collection) {
            for (Object k : (Collection<?>) delete) map.remove(String.valueOf(k));
        }
        Serializable put = diff.getSerializable("put");
        if (put instanceof Map) {
            for (Map.Entry<?, ?> e : ((Map<?, ?>) put).entrySet()) {
                map.put(String.valueOf(e.getKey()), e.getValue());
            }
        }
        return map;
    }

    /** Sends the settings to TypeFxService; values it cannot store are left out. */
    private void save(Map<String, Object> map) {
        StringBuilder sb = new StringBuilder();
        for (Map.Entry<String, Object> e : new TreeMap<>(map).entrySet()) {
            Object v = e.getValue();
            if (!(v instanceof Boolean || v instanceof Number || v instanceof String)) continue;
            String value = String.valueOf(v);
            if (!KEY.matcher(e.getKey()).matches() || !VALUE.matcher(value).matches()) continue;
            sb.append(e.getKey()).append('=').append(value).append(';');
        }
        Parcel data = Parcel.obtain();
        Parcel reply = Parcel.obtain();
        try {
            data.writeInterfaceToken(TypeFx.DESCRIPTOR);
            data.writeString(sb.toString());
            mService.transact(TypeFx.TRANSACTION_SET_CONFIG, data, reply, 0);
            reply.readException();
        } catch (RemoteException e) {
            throw new IllegalStateException(e);
        } finally {
            data.recycle();
            reply.recycle();
        }
    }
}
