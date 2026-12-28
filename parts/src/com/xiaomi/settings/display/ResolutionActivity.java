// SPDX-License-Identifier: Apache-2.0

package com.xiaomi.settings.display;

import static android.view.Display.DEFAULT_DISPLAY;

import android.app.Activity;
import android.app.AlertDialog;
import android.graphics.Point;
import android.os.Bundle;
import android.os.CountDownTimer;
import android.os.RemoteException;
import android.os.UserHandle;
import android.util.Log;
import android.view.IWindowManager;
import android.view.WindowManagerGlobal;
import android.widget.Toast;

import com.xiaomi.settings.R;

/** Switch the render size without advertising a non-existent panel timing. */
public final class ResolutionActivity extends Activity {
    private static final String TAG = "XiaomiResolution";
    private static final int PREVIEW_MS = 15000;

    private final IWindowManager mWm = WindowManagerGlobal.getWindowManagerService();
    private AlertDialog mDialog;
    private CountDownTimer mTimer;
    private Mode mPrevious;

    private record Mode(int width, int height, int density) {
        static final Mode HIGH = new Mode(1080, 2400, 420);
        static final Mode FULL = new Mode(1440, 3200, 560);

        boolean sameSize(Mode other) {
            return width == other.width && height == other.height;
        }

        // Carry the user's display zoom across the two 20:9 render sizes.
        Mode withZoomFrom(Mode current) {
            if (!current.sameSize(HIGH) && !current.sameSize(FULL)) return this;
            int scaled = Math.round((float) current.density * width / current.width);
            return new Mode(width, height, scaled);
        }
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        // Size is global, but density is stored per user.
        if (UserHandle.myUserId() != UserHandle.USER_SYSTEM) {
            Toast.makeText(this, R.string.resolution_owner_only, Toast.LENGTH_LONG).show();
            finish();
            return;
        }
        try {
            Point nativeSize = new Point();
            mWm.getInitialDisplaySize(DEFAULT_DISPLAY, nativeSize);
            if (!nativeSize.equals(Mode.FULL.width, Mode.FULL.height)) {
                throw new IllegalStateException("Unexpected display " + nativeSize);
            }
            Mode current = readMode();
            int checked = current.sameSize(Mode.HIGH) ? 0 : current.sameSize(Mode.FULL) ? 1 : -1;
            String[] choices = {
                    getString(R.string.resolution_high), getString(R.string.resolution_full)
            };
            mDialog = new AlertDialog.Builder(this)
                    .setTitle(R.string.resolution_title)
                    .setSingleChoiceItems(choices, checked, (dialog, index) -> {
                        dialog.dismiss();
                        if (index == checked) {
                            finish();
                            return;
                        }
                        preview(index == 0 ? Mode.HIGH : Mode.FULL);
                    })
                    .setNegativeButton(android.R.string.cancel, (dialog, which) -> finish())
                    .setOnCancelListener(dialog -> finish())
                    .show();
        } catch (RemoteException | RuntimeException e) {
            failed(e);
        }
    }

    private Mode readMode() throws RemoteException {
        Point size = new Point();
        mWm.getBaseDisplaySize(DEFAULT_DISPLAY, size);
        return new Mode(size.x, size.y, mWm.getBaseDisplayDensity(DEFAULT_DISPLAY));
    }

    private void apply(Mode mode) throws RemoteException {
        if (mode.sameSize(Mode.FULL)) {
            mWm.clearForcedDisplaySize(DEFAULT_DISPLAY);
        } else {
            mWm.setForcedDisplaySize(DEFAULT_DISPLAY, mode.width, mode.height);
        }
        if (mode.density == mWm.getInitialDisplayDensity(DEFAULT_DISPLAY)) {
            mWm.clearForcedDisplayDensityForUser(DEFAULT_DISPLAY, UserHandle.USER_SYSTEM);
        } else {
            mWm.setForcedDisplayDensityForUser(DEFAULT_DISPLAY, mode.density, UserHandle.USER_SYSTEM);
        }
        if (!mode.equals(readMode())) {
            throw new IllegalStateException("WindowManager did not apply " + mode);
        }
    }

    private void preview(Mode requested) {
        try {
            mPrevious = readMode();
            Mode target = requested.withZoomFrom(mPrevious);
            apply(target);
            mDialog = new AlertDialog.Builder(this)
                    .setTitle(R.string.resolution_confirm)
                    .setMessage(countdown(target, PREVIEW_MS))
                    .setPositiveButton(R.string.resolution_keep, (dialog, which) -> {
                        mPrevious = null;
                        finish();
                    })
                    .setNegativeButton(R.string.resolution_revert, (dialog, which) -> revert())
                    .setOnCancelListener(dialog -> revert())
                    .show();
            mTimer = new CountDownTimer(PREVIEW_MS, 1000) {
                @Override
                public void onTick(long remaining) {
                    mDialog.setMessage(countdown(target, remaining));
                }

                @Override
                public void onFinish() {
                    revert();
                }
            }.start();
        } catch (RemoteException | RuntimeException e) {
            failed(e);
        }
    }

    private String countdown(Mode target, long remaining) {
        return getString(R.string.resolution_countdown, target.width, target.height,
                (remaining + 999) / 1000);
    }

    private void failed(Exception e) {
        Log.e(TAG, "Could not change render size", e);
        Toast.makeText(this, R.string.resolution_failed, Toast.LENGTH_LONG).show();
        revert();
    }

    private void revert() {
        Mode previous = mPrevious;
        mPrevious = null;
        if (previous != null) {
            try {
                apply(previous);
            } catch (RemoteException | RuntimeException e) {
                Log.e(TAG, "Could not restore " + previous, e);
                Toast.makeText(this, R.string.resolution_failed, Toast.LENGTH_LONG).show();
            }
        }
        finish();
    }

    @Override
    protected void onStop() {
        if (mTimer != null) mTimer.cancel();
        if (mDialog != null) mDialog.dismiss();
        // Nothing should remain behind the dialog when the user leaves Settings.
        if (!isFinishing() || mPrevious != null) revert();
        super.onStop();
    }
}
