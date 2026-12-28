/*
 * Copyright (C) 2026 Neokoni
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

package com.xiaomi.settings.display;

import static com.xiaomi.settings.display.DcDimmingService.DC_DIMMING_STATE;

import android.provider.Settings;
import android.service.quicksettings.Tile;
import android.service.quicksettings.TileService;

/**
 * Quick settings tile for the Xiaomi hardware DC dimming (anti-flicker) mode.
 * DcDimmingService observes the same setting and applies it to the display HAL.
 */
public class DcDimmingTileService extends TileService {

    private boolean isDcDimmingEnabled() {
        return Settings.System.getInt(getContentResolver(), DC_DIMMING_STATE, 0) == 1;
    }

    private void updateTile() {
        final Tile tile = getQsTile();
        if (tile == null) {
            return;
        }
        tile.setState(isDcDimmingEnabled() ? Tile.STATE_ACTIVE : Tile.STATE_INACTIVE);
        tile.updateTile();
    }

    @Override
    public void onStartListening() {
        super.onStartListening();
        updateTile();
    }

    @Override
    public void onTileAdded() {
        super.onTileAdded();
        updateTile();
    }

    @Override
    public void onClick() {
        super.onClick();
        final boolean enabled = !isDcDimmingEnabled();
        Settings.System.putInt(getContentResolver(), DC_DIMMING_STATE, enabled ? 1 : 0);
        updateTile();
    }
}
