/*
 * SPDX-FileCopyrightText: 2026 The Shinkai Project
 * SPDX-License-Identifier: Apache-2.0
 */
package com.android.typefx.host;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.SystemClock;
import android.provider.Settings;

import com.android.internal.widget.typefx.TypeFx;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Objects;
import java.util.Set;
import java.util.regex.Pattern;

/**
 * The module's settings as read-only remote preferences, as an Xposed framework gives a hooked
 * app. They live in Settings.Global typefx_config (key=value;...), written by TypeFxService
 * when the TypeFx app saves them; this re-reads them at most once a second.
 */
final class ModulePrefs implements SharedPreferences {
    private static final Pattern INT = Pattern.compile("-?[0-9]{1,9}");
    private static final Pattern NUMBER = Pattern.compile("-?[0-9]{1,18}");
    private static ModulePrefs sInstance;

    private final Context mContext;
    private final List<OnSharedPreferenceChangeListener> mListeners = new ArrayList<>();
    private Map<String, Object> mMap = new HashMap<>();
    private String mRaw;
    private long mReadAt = -1;

    static synchronized ModulePrefs get(Context context) {
        if (sInstance == null) sInstance = new ModulePrefs(context.getApplicationContext());
        return sInstance;
    }

    private ModulePrefs(Context context) {
        mContext = context;
    }

    /** Parses key=value;... into booleans, ints, longs, floats and strings. */
    static Map<String, Object> parse(String raw) {
        Map<String, Object> map = new HashMap<>();
        if (raw == null) return map;
        for (String part : raw.split(";")) {
            int eq = part.indexOf('=');
            if (eq <= 0) continue;
            String k = part.substring(0, eq);
            String v = part.substring(eq + 1);
            if (v.equals("true") || v.equals("false")) {
                map.put(k, Boolean.valueOf(v));
            } else if (INT.matcher(v).matches()) {
                map.put(k, Integer.valueOf(v));
            } else if (NUMBER.matcher(v).matches()) {
                map.put(k, Long.valueOf(v));
            } else {
                try {
                    map.put(k, Float.valueOf(v));
                } catch (NumberFormatException e) {
                    map.put(k, v);
                }
            }
        }
        return map;
    }

    /** Reads the setting again if it was last read over a second ago. */
    private Map<String, Object> map() {
        List<String> changed = null;
        List<OnSharedPreferenceChangeListener> listeners = null;
        Map<String, Object> map;
        synchronized (this) {
            long now = SystemClock.uptimeMillis();
            if (mReadAt < 0 || now - mReadAt >= 1000) {
                mReadAt = now;
                String raw = Settings.Global.getString(mContext.getContentResolver(),
                        TypeFx.SETTING);
                if (!Objects.equals(raw, mRaw)) {
                    Map<String, Object> next = parse(raw);
                    if (mRaw != null || raw != null) {
                        Set<String> keys = new HashSet<>(mMap.keySet());
                        keys.addAll(next.keySet());
                        changed = new ArrayList<>();
                        for (String k : keys) {
                            if (!Objects.equals(mMap.get(k), next.get(k))) changed.add(k);
                        }
                        listeners = new ArrayList<>(mListeners);
                    }
                    mRaw = raw;
                    mMap = next;
                }
            }
            map = mMap;
        }
        if (changed != null) {
            for (OnSharedPreferenceChangeListener l : listeners) {
                for (String k : changed) l.onSharedPreferenceChanged(this, k);
            }
        }
        return map;
    }

    @Override
    public Map<String, ?> getAll() {
        return new HashMap<>(map());
    }

    @Override
    public String getString(String key, String defValue) {
        Object v = map().get(key);
        return v == null ? defValue : v.toString();
    }

    @Override
    public Set<String> getStringSet(String key, Set<String> defValues) {
        return defValues;
    }

    @Override
    public int getInt(String key, int defValue) {
        Object v = map().get(key);
        return v instanceof Number ? ((Number) v).intValue() : defValue;
    }

    @Override
    public long getLong(String key, long defValue) {
        Object v = map().get(key);
        return v instanceof Number ? ((Number) v).longValue() : defValue;
    }

    @Override
    public float getFloat(String key, float defValue) {
        Object v = map().get(key);
        return v instanceof Number ? ((Number) v).floatValue() : defValue;
    }

    @Override
    public boolean getBoolean(String key, boolean defValue) {
        Object v = map().get(key);
        return v instanceof Boolean ? (Boolean) v : defValue;
    }

    @Override
    public boolean contains(String key) {
        return map().containsKey(key);
    }

    @Override
    public Editor edit() {
        throw new UnsupportedOperationException("Remote preferences are read-only here");
    }

    @Override
    public synchronized void registerOnSharedPreferenceChangeListener(
            OnSharedPreferenceChangeListener listener) {
        if (!mListeners.contains(listener)) mListeners.add(listener);
    }

    @Override
    public synchronized void unregisterOnSharedPreferenceChangeListener(
            OnSharedPreferenceChangeListener listener) {
        mListeners.remove(listener);
    }
}
