/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#ifndef STARK_REPLAY_H
#define STARK_REPLAY_H

#include "common/array.h"
#include "common/str.h"

namespace Stark {

struct Replay {
	// Keep replay files separate from the engine's numbered save slots (0-999).
	static const int kFirstSlot = 1000;
	static const int kQuickSlots = 2;
	static const int kCheckpointSlots = 10;
	static const int kSlotCount = kQuickSlots + kCheckpointSlots;

	static int lastSaveIndex(bool quick);
	static bool isReplaySlot(int slot) {
		return slot >= kFirstSlot && slot < kFirstSlot + kSlotCount;
	}

	enum Panel {
		kClosed,
		kOptions,
		kHistory,
		kSearch
	};

	enum Setting {
		kLabels,
		kColors,
		kSize,
		kInventoryHints,
		kSpeed,
		kWheel,
		kFocus,
		kInterval,
		kContrast,
		kRunning,
		kAccelerate,
		kOpacity,
		kCaptions,
		kSeen,
		kCount
	};

	// All panels share the same header row and one row per setting.
	static const int kPanelRows = kCount + 1;
	static_assert(kSlotCount + 2 <= kPanelRows, "Save history needs a header and footer");

	int value[kCount] = {};
	Panel panel = kClosed;
	bool clean = false, fast = false, shift = false, exploring = false;
	uint32 elapsed = 0, noticeTime = 0;
	int pending = -1, page = 0;
	int hover = -1;
	Common::String notice, query;
	Common::String rows[kPanelRows];
	Common::Array<Common::String> matches, seen;

	void message(const Common::String &s) {
		notice = s;
		noticeTime = 2400;
	}
	void refresh();
	void setup();
	void reloadSettings();
	void option(int i, int direction = 1);
	void search();
	void clearHeld() { shift = fast = false; }
};

Replay &replay();

} // End of namespace Stark

#endif // STARK_REPLAY_H
