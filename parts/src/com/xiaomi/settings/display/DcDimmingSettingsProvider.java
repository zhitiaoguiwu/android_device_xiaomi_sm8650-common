package com.xiaomi.settings.display;

import static com.android.settingslib.drawer.TileUtils.META_DATA_PREFERENCE_GROUP_KEY;
import static com.xiaomi.settings.display.DcDimmingService.DC_DIMMING_STATE;

import android.Manifest;
import android.content.ContentResolver;
import android.database.ContentObserver;
import android.net.Uri;
import android.os.Binder;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;

import com.android.settingslib.drawer.EntriesProvider;
import com.android.settingslib.drawer.EntryController;
import com.android.settingslib.drawer.ProviderSwitch;
import com.xiaomi.settings.R;

import java.util.List;

public final class DcDimmingSettingsProvider extends EntriesProvider {

    private static final String AUTHORITY = "com.xiaomi.settings.dc_dimming";
    private static final String KEY = "xiaomi_dc_dimming";

    @Override
    public boolean onCreate() {
        if (!super.onCreate()) {
            return false;
        }

        final ContentResolver resolver = getContext().getContentResolver();
        final Uri switchUri = new Uri.Builder()
                .scheme(ContentResolver.SCHEME_CONTENT)
                .authority(AUTHORITY)
                .appendPath(METHOD_IS_CHECKED)
                .appendPath(KEY)
                .build();
        resolver.registerContentObserver(Settings.System.getUriFor(DC_DIMMING_STATE), false,
                new ContentObserver(new Handler(Looper.getMainLooper())) {
                    @Override
                    public void onChange(boolean selfChange) {
                        resolver.notifyChange(switchUri, null, 0);
                    }
                });
        return true;
    }

    @Override
    protected List<? extends EntryController> createEntryControllers() {
        return List.of(new DcDimmingSwitch(getContext().getContentResolver()));
    }

    @Override
    public Bundle call(String method, String arg, Bundle extras) {
        getContext().enforceCallingOrSelfPermission(Manifest.permission.WRITE_SECURE_SETTINGS,
                "Access to the DC dimming switch requires WRITE_SECURE_SETTINGS");
        return Binder.withCleanCallingIdentity(() -> super.call(method, arg, extras));
    }

    private static final class DcDimmingSwitch extends EntryController implements ProviderSwitch {

        private final ContentResolver mResolver;

        DcDimmingSwitch(ContentResolver resolver) {
            mResolver = resolver;
        }

        @Override
        public String getKey() {
            return KEY;
        }

        @Override
        protected MetaData getMetaData() {
            return new MetaData("com.android.settings.category.ia.display") {
                @Override
                protected Bundle build() {
                    final Bundle metadata = super.build();
                    metadata.putString(META_DATA_PREFERENCE_GROUP_KEY, "category_other");
                    return metadata;
                }
            }.setTitle(R.string.dc_dimming_title).setSummary(R.string.dc_dimming_summary);
        }

        @Override
        public boolean isSwitchChecked() {
            return Settings.System.getInt(mResolver, DC_DIMMING_STATE, 0) == 1;
        }

        @Override
        public boolean onSwitchCheckedChanged(boolean checked) {
            return Settings.System.putInt(mResolver, DC_DIMMING_STATE, checked ? 1 : 0);
        }

        @Override
        public String getSwitchErrorMessage(boolean attemptedChecked) {
            return null;
        }
    }
}
